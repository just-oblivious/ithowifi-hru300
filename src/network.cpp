// SPDX-License-Identifier: GPL-3.0-or-later
#include "network.h"

#include <algorithm>
#include <array>
#include <atomic>
#include <cctype>
#include <cstring>
#include <span>

#include <dns_answer.h>
#include <esp_event.h>
#include <esp_log.h>
#include <esp_mac.h>
#include <esp_netif.h>
#include <esp_timer.h>
#include <esp_wifi.h>
#include <freertos/FreeRTOS.h>
#include <freertos/task.h>
#include <ip_address.h>
#include <lwip/udp.h>
#include <mdns.h>
#include <record.h>
#ifdef HRU_QEMU
#include <esp_eth.h>
#include <esp_eth_mac_openeth.h>
#endif

#include "hardware.h"
#include "migration.h"
#include "storage.h"

namespace network {

namespace {

constexpr const char *kTag = "network";
constexpr const char *kDefaultHostname = "ithowifi-hru300";
constexpr const char *kDefaultApPassword = "hru300-setup";
constexpr std::array<uint8_t, 4> kApAddress = {192, 168, 4, 1}; // the default of ESP-IDF
constexpr int64_t kApAfter = 60 * 1000000LL;     // without a connection
constexpr int64_t kApStopAfter = 60 * 1000000LL; // with one
constexpr int64_t kSearchLimit = 15 * 1000000LL;
constexpr int64_t kTryAgain = 15 * 1000000LL;
constexpr int64_t kTryAgainInUse = 5 * 60 * 1000000LL; // while someone uses the access point
constexpr const char *kStored = "wifi";

Settings current;
esp_netif_t *station = nullptr;
std::atomic<bool> connected{false}, apRunning{false};
std::atomic<int> apClients{0};
std::atomic<int64_t> changedAt{0};
bool apForced = false;
std::atomic<bool> searching{false};
int64_t searchedAt = 0;
std::vector<Network> networks;

bool isAddress(const std::string &text, uint32_t &out) {
	const auto address = parseIpAddress(text);
	if (address)
		memcpy(&out, address->data(), sizeof out); // both have the first number first
	return address.has_value();
}

// The access point has this name too, and that can't be longer.
bool isHostname(const std::string &name) {
	return !name.empty() && name.size() <= 31 && name.front() != '-' && name.back() != '-' &&
		std::ranges::all_of(name, [](unsigned char c) { return c < 0x80 && (std::isalnum(c) || c == '-'); });
}

// Makes http://<name>.local work.
void announce() {
	esp_err_t result = mdns_init();
	if (result == ESP_OK)
		result = mdns_hostname_set(current.hostname.c_str());
	if (result == ESP_OK)
		result = mdns_service_add("HRU 300", "_http", "_tcp", 80, nullptr, 0);
	if (result != ESP_OK)
		ESP_LOGE(kTag, "no mDNS: %s", esp_err_to_name(result));
}

void setDns(esp_netif_dns_type_t type, const std::string &text) {
	esp_netif_dns_info_t dns = {};
	dns.ip.type = ESP_IPADDR_TYPE_V4;
	if (isAddress(text, dns.ip.u_addr.ip4.addr) && dns.ip.u_addr.ip4.addr)
		esp_netif_set_dns_info(station, type, &dns);
}

void setAddress() {
	esp_netif_set_hostname(station, current.hostname.c_str());
	esp_netif_ip_info_t ip = {};
	if (current.dhcp)
		return;
	if (!isAddress(current.address, ip.ip.addr) || !isAddress(current.mask, ip.netmask.addr) || !isAddress(current.gateway, ip.gw.addr) || !ip.ip.addr) {
		ESP_LOGE(kTag, "the fixed address isn't valid, using DHCP");
		return;
	}
	esp_netif_dhcpc_stop(station);
	esp_netif_set_ip_info(station, &ip);
	setDns(ESP_NETIF_DNS_MAIN, current.dns1);
	setDns(ESP_NETIF_DNS_BACKUP, current.dns2);
}

void setConnected(bool now) {
	if (connected.exchange(now) != now)
		changedAt = esp_timer_get_time();
	hardware::showNetwork(now);
}

void onAddress(void *, esp_event_base_t, int32_t id, void *data) {
	if (id == IP_EVENT_STA_GOT_IP || id == IP_EVENT_ETH_GOT_IP) {
		const auto *event = static_cast<ip_event_got_ip_t *>(data);
		ESP_LOGW(kTag, "connected, address " IPSTR, IP2STR(&event->ip_info.ip));
		setConnected(true);
	} else if (id == IP_EVENT_STA_LOST_IP) {
		setConnected(false);
	}
}

void loadSettings() {
	if (const auto stored = storage::text(kStored)) {
		Record record = unpackRecord(*stored);
		current.ssid = record["ssid"];
		current.password = record["password"];
		current.hostname = record["hostname"];
		current.dhcp = record["dhcp"] != "0";
		current.address = record["address"];
		current.mask = record["mask"];
		current.gateway = record["gateway"];
		current.dns1 = record["dns1"];
		current.dns2 = record["dns2"];
		current.apPassword = record["ap_password"];
		if (const auto domains = record.find("domains"); domains != record.end()) // earlier versions didn't have them
			current.domains = parseDomains(domains->second).value_or(current.domains);
	} else if (const auto ssid = storage::text("ssid"); ssid && !ssid->empty()) { // earlier versions stored them one by one
		const auto get = [](const char *key) { return storage::text(key).value_or(""); };
		current.ssid = *ssid;
		current.password = get("password");
		current.hostname = get("hostname");
		current.dhcp = storage::number("dhcp").value_or(1) != 0;
		current.address = get("address");
		current.mask = get("mask");
		current.gateway = get("gateway");
		current.dns1 = get("dns1");
		current.dns2 = get("dns2");
		current.apPassword = get("ap_password");
	} else if (auto migrated = readIthowifiSettings()) {
		current = *migrated;
	}
	// Keep a name that the user gave to ithowifi, but not ithowifi's default.
	if (!isHostname(current.hostname) || (current.migrated && current.hostname.starts_with("nrg-itho-")))
		current.hostname = kDefaultHostname;
	if (current.apPassword.size() < 8 || current.apPassword.size() > 63)
		current.apPassword = kDefaultApPassword;
	// The page doesn't show the second one, so nobody could correct it there.
	for (std::string *dns : {&current.dns1, &current.dns2})
		if (!parseIpAddress(*dns))
			dns->clear();
}

#ifdef HRU_QEMU

// The emulator has a network card instead of WiFi.
void start() {
	esp_netif_config_t config = ESP_NETIF_DEFAULT_ETH();
	station = esp_netif_new(&config);
	setAddress();
	eth_mac_config_t macConfig = ETH_MAC_DEFAULT_CONFIG();
	eth_phy_config_t phyConfig = ETH_PHY_DEFAULT_CONFIG();
	phyConfig.autonego_timeout_ms = 100;
	esp_eth_config_t ethConfig = ETH_DEFAULT_CONFIG(esp_eth_mac_new_openeth(&macConfig), esp_eth_phy_new_dp83848(&phyConfig));
	esp_eth_handle_t handle = nullptr;
	ESP_ERROR_CHECK(esp_eth_driver_install(&ethConfig, &handle));
	ESP_ERROR_CHECK(esp_netif_attach(station, esp_eth_new_netif_glue(handle)));
	if (!current.ssid.empty()) // stands in for a network that can be reached
		ESP_ERROR_CHECK(esp_eth_start(handle));
}

#else

udp_pcb *dns = nullptr; // only for the TCP/IP task

void onDnsQuery(void *, udp_pcb *pcb, pbuf *query, const ip_addr_t *from, uint16_t port) {
	std::vector<uint8_t> bytes(std::min<size_t>(query->tot_len, kMaxDnsQuery + 1)); // one too many gets no answer
	pbuf_copy_partial(query, bytes.data(), static_cast<uint16_t>(bytes.size()), 0);
	pbuf_free(query);
	const std::vector<uint8_t> answer = answerDns(bytes, kApAddress);
	if (answer.empty())
		return;
	if (pbuf *out = pbuf_alloc(PBUF_TRANSPORT, static_cast<uint16_t>(answer.size()), PBUF_RAM)) {
		pbuf_take(out, answer.data(), static_cast<uint16_t>(answer.size()));
		udp_sendto(pcb, out, from, port);
		pbuf_free(out);
	}
}

// Gives every name the add-on's address, but only on the access point. A phone then opens the page by itself.
esp_err_t startDns(void *) {
	if (dns)
		return ESP_OK;
	dns = udp_new_ip_type(IPADDR_TYPE_V4);
	if (!dns)
		return ESP_ERR_NO_MEM;
	ip_addr_t own;
	IP_ADDR4(&own, kApAddress[0], kApAddress[1], kApAddress[2], kApAddress[3]);
	if (udp_bind(dns, &own, 53) != ERR_OK) {
		udp_remove(dns);
		dns = nullptr;
		return ESP_FAIL;
	}
	udp_recv(dns, onDnsQuery, nullptr);
	return ESP_OK;
}

esp_err_t stopDns(void *) {
	if (dns)
		udp_remove(dns);
	dns = nullptr;
	return ESP_OK;
}

void startAccessPoint() {
	wifi_config_t config = {};
	const std::string name = current.hostname.substr(0, 31);
	memcpy(config.ap.ssid, name.data(), name.size());
	config.ap.ssid_len = static_cast<uint8_t>(name.size());
	memcpy(config.ap.password, current.apPassword.data(), current.apPassword.size());
	config.ap.authmode = WIFI_AUTH_WPA2_PSK;
	config.ap.max_connection = 4;
	config.ap.channel = 1;
	esp_wifi_set_mode(WIFI_MODE_APSTA); // the search for networks needs both
	esp_wifi_set_config(WIFI_IF_AP, &config);
	apRunning = true;
	if (esp_netif_tcpip_exec(startDns, nullptr) != ESP_OK)
		ESP_LOGE(kTag, "no DNS on the access point"); // the page still opens at its address
	ESP_LOGW(kTag, "access point %s started, open http://192.168.4.1", name.c_str());
}

void stopAccessPoint() {
	esp_netif_tcpip_exec(stopDns, nullptr);
	esp_wifi_set_mode(WIFI_MODE_STA);
	apRunning = false;
	ESP_LOGW(kTag, "access point stopped");
}

void onWifi(void *, esp_event_base_t, int32_t id, void *data) {
	switch (id) {
	case WIFI_EVENT_STA_CONNECTED: esp_netif_create_ip6_linklocal(station); break;
	case WIFI_EVENT_STA_DISCONNECTED:
		if (connected)
			ESP_LOGW(kTag, "disconnected, reason %d", static_cast<wifi_event_sta_disconnected_t *>(data)->reason);
		setConnected(false);
		break;
	case WIFI_EVENT_SCAN_DONE: searching = false; break;
	case WIFI_EVENT_AP_STACONNECTED: apClients++; break;
	case WIFI_EVENT_AP_STADISCONNECTED: apClients--; break;
	default: break;
	}
}

// Connects again after a loss, and starts and stops the access point.
void watch(void *) {
	int64_t triedAt = 0;
	while (true) {
		vTaskDelay(pdMS_TO_TICKS(1000));
		const int64_t now = esp_timer_get_time();
		// Each attempt interrupts the access point, so make few of them while someone uses it. But a phone can join by itself and
		// stay, so do go on.
		if (!connected && !current.ssid.empty() && !searching && now - triedAt > (apClients == 0 ? kTryAgain : kTryAgainInUse)) {
			triedAt = now;
			esp_wifi_connect();
		}
		if (!connected && !apRunning && now - changedAt > kApAfter)
			startAccessPoint();
		if (connected && apRunning && !apForced && apClients == 0 && now - changedAt > kApStopAfter)
			stopAccessPoint();
	}
}

void start() {
	station = esp_netif_create_default_wifi_sta();
	esp_netif_create_default_wifi_ap();
	wifi_init_config_t init = WIFI_INIT_CONFIG_DEFAULT();
	init.nvs_enable = false; // ithowifi keeps its own values there
	ESP_ERROR_CHECK(esp_wifi_init(&init));
	ESP_ERROR_CHECK(esp_wifi_set_storage(WIFI_STORAGE_RAM));
	ESP_ERROR_CHECK(esp_event_handler_register(WIFI_EVENT, ESP_EVENT_ANY_ID, onWifi, nullptr));
	setAddress();
	ESP_ERROR_CHECK(esp_wifi_set_mode(WIFI_MODE_STA));
	if (!current.ssid.empty()) {
		wifi_config_t config = {};
		strncpy(reinterpret_cast<char *>(config.sta.ssid), current.ssid.c_str(), sizeof config.sta.ssid);
		strncpy(reinterpret_cast<char *>(config.sta.password), current.password.c_str(), sizeof config.sta.password);
		config.sta.scan_method = WIFI_ALL_CHANNEL_SCAN;
		config.sta.sort_method = WIFI_CONNECT_AP_BY_SIGNAL;
		config.sta.pmf_cfg.capable = true;
		ESP_ERROR_CHECK(esp_wifi_set_config(WIFI_IF_STA, &config));
	}
	ESP_ERROR_CHECK(esp_wifi_start());
	esp_wifi_set_ps(WIFI_PS_NONE);
	if (apForced || current.ssid.empty())
		startAccessPoint();
	if (!current.ssid.empty())
		esp_wifi_connect();
	xTaskCreatePinnedToCore(watch, "network", 4096, nullptr, 5, nullptr, 0);
}

#endif

} // namespace

void begin(bool forceAccessPoint) {
	apForced = forceAccessPoint;
	loadSettings();
	ESP_ERROR_CHECK(esp_netif_init());
	ESP_ERROR_CHECK(esp_event_loop_create_default());
	ESP_ERROR_CHECK(esp_event_handler_register(IP_EVENT, ESP_EVENT_ANY_ID, onAddress, nullptr));
	start();
	announce();
}

const Settings &settings() { return current; }

bool isAccessPoint(uint32_t address) { return apRunning && memcmp(&address, kApAddress.data(), sizeof address) == 0; }

Info info() {
	Info i;
	i.connected = connected;
	i.accessPoint = apRunning;
	i.ssid = current.ssid;
	uint8_t mac[6] = {};
	esp_read_mac(mac, ESP_MAC_WIFI_STA);
	char text[48];
	snprintf(text, sizeof text, MACSTR, MAC2STR(mac));
	i.mac = text;
	esp_netif_ip_info_t ip;
	if (station && esp_netif_get_ip_info(station, &ip) == ESP_OK) {
		snprintf(text, sizeof text, IPSTR, IP2STR(&ip.ip));
		i.address = text;
	}
	esp_ip6_addr_t ip6;
	if (station && (esp_netif_get_ip6_global(station, &ip6) == ESP_OK || esp_netif_get_ip6_linklocal(station, &ip6) == ESP_OK)) {
		snprintf(text, sizeof text, IPV6STR, IPV62STR(ip6));
		i.address6 = text;
	}
#ifndef HRU_QEMU
	esp_wifi_sta_get_rssi(&i.signal);
#endif
	return i;
}

std::string store(const Settings &s) {
	uint32_t address, ignored;
	if (s.ssid.empty() || s.ssid.size() > 32)
		return "The network name has to have 1 to 32 characters.";
	if (!s.password.empty() && (s.password.size() < 8 || s.password.size() > 64))
		return "The password has to have 8 to 64 characters, or none.";
	if (!isHostname(s.hostname))
		return "The hostname has to have 1 to 31 letters, digits, or hyphens, without a hyphen at the start or the end.";
	if (!s.dhcp) {
		if (!isAddress(s.address, address) || !address || !isAddress(s.mask, ignored) || !isAddress(s.gateway, ignored))
			return "A fixed address needs a valid address, mask, and gateway, such as 192.168.1.50, without extra zeros.";
		for (const std::string *dns : {&s.dns1, &s.dns2})
			if (!dns->empty() && !isAddress(*dns, ignored))
				return "The DNS address isn't valid.";
	}
	const auto domains = parseDomains(s.domains);
	if (!domains)
		return "The allowed domains have to be names such as example.com, with spaces between them and at most 200 characters in total. Leave out http:// and the port.";
	const Record record = {{"ssid", s.ssid}, {"password", s.password}, {"hostname", s.hostname}, {"dhcp", s.dhcp ? "1" : "0"}, {"address", s.address},
		{"mask", s.mask}, {"gateway", s.gateway}, {"dns1", s.dns1}, {"dns2", s.dns2}, {"ap_password", s.apPassword}, {"domains", *domains}};
	return storage::setText(kStored, packRecord(record)) ? "" : "The settings can't be stored.";
}

void forget() {
	storage::remove("ssid"); // of an earlier version, and first, because those count again without the others
	storage::remove(kStored);
}

bool startSearch() {
	const int64_t now = esp_timer_get_time();
	if (searching && now - searchedAt < kSearchLimit)
		return true;
	networks.clear();
	searchedAt = now;
	searching = true;
#ifndef HRU_QEMU
	wifi_scan_config_t config = {};
	config.home_chan_dwell_time = 100; // ms between two channels, for those who use the access point
	if (const esp_err_t result = esp_wifi_scan_start(&config, false); result != ESP_OK) {
		ESP_LOGW(kTag, "can't look for networks: %s", esp_err_to_name(result));
		searching = false;
		return false;
	}
#endif
	return true;
}

std::optional<std::vector<Network>> found() {
#ifdef HRU_QEMU
	if (searching && esp_timer_get_time() - searchedAt < 2 * 1000000LL)
		return std::nullopt;
	searching = false;
	networks = {{"Emulated", -48, false}, {"Emulated guests", -63, true}, {"Neighbors", -84, false}};
#else
	if (searching)
		return std::nullopt;
	uint16_t count = 0;
	if (networks.empty() && searchedAt && esp_wifi_scan_get_ap_num(&count) == ESP_OK && count) {
		count = std::min<uint16_t>(count, 40);
		std::vector<wifi_ap_record_t> records(count);
		if (esp_wifi_scan_get_ap_records(&count, records.data()) == ESP_OK) // the strongest first
			for (const wifi_ap_record_t &r : std::span(records).first(count)) {
				const std::string ssid(reinterpret_cast<const char *>(r.ssid), strnlen(reinterpret_cast<const char *>(r.ssid), 32));
				if (!ssid.empty() && std::ranges::find(networks, ssid, &Network::ssid) == networks.end())
					networks.push_back({ssid, r.rssi, r.authmode == WIFI_AUTH_OPEN});
			}
	}
#endif
	return networks;
}

} // namespace network
