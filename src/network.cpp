// SPDX-License-Identifier: GPL-3.0-or-later
#include "network.h"

#include <atomic>
#include <cstring>

#include <esp_event.h>
#include <esp_log.h>
#include <esp_mac.h>
#include <esp_netif.h>
#include <esp_timer.h>
#include <esp_wifi.h>
#include <freertos/FreeRTOS.h>
#include <freertos/task.h>
#include <lwip/ip4_addr.h>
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
constexpr const char *kDefaultApPassword = "hru300-setup";
constexpr int64_t kApAfter = 60 * 1000000LL;     // without a connection
constexpr int64_t kApStopAfter = 60 * 1000000LL; // with one

Settings current;
esp_netif_t *station = nullptr;
std::atomic<bool> connected{false}, apRunning{false};
std::atomic<int> apClients{0};
std::atomic<int64_t> changedAt{0};
bool apForced = false;

bool isAddress(const std::string &text, uint32_t &out) {
	ip4_addr_t address;
	if (!ip4addr_aton(text.c_str(), &address))
		return false;
	out = address.addr;
	return true;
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
	if (const auto ssid = storage::text("ssid"); ssid && !ssid->empty()) {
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
	if (current.hostname.empty()) {
		uint8_t mac[6] = {};
		esp_read_mac(mac, ESP_MAC_WIFI_STA);
		char name[16];
		snprintf(name, sizeof name, "hru300-%02x%02x", mac[4], mac[5]);
		current.hostname = name;
	}
	if (current.apPassword.size() < 8 || current.apPassword.size() > 63)
		current.apPassword = kDefaultApPassword;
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

void startAccessPoint() {
	wifi_config_t config = {};
	const std::string name = current.hostname.substr(0, 31);
	memcpy(config.ap.ssid, name.data(), name.size());
	config.ap.ssid_len = static_cast<uint8_t>(name.size());
	memcpy(config.ap.password, current.apPassword.data(), current.apPassword.size());
	config.ap.authmode = WIFI_AUTH_WPA2_PSK;
	config.ap.max_connection = 4;
	config.ap.channel = 1;
	esp_wifi_set_mode(current.ssid.empty() ? WIFI_MODE_AP : WIFI_MODE_APSTA);
	esp_wifi_set_config(WIFI_IF_AP, &config);
	apRunning = true;
	ESP_LOGW(kTag, "access point %s started, open http://192.168.4.1", name.c_str());
}

void stopAccessPoint() {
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
		// A search for the network interrupts the access point, so leave it alone while someone uses it.
		if (!connected && !current.ssid.empty() && apClients == 0 && now - triedAt > 15 * 1000000LL) {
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
}

const Settings &settings() { return current; }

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
	uint32_t ignored;
	if (s.ssid.empty() || s.ssid.size() > 32)
		return "The network name has to have 1 to 32 characters.";
	if (!s.password.empty() && (s.password.size() < 8 || s.password.size() > 64))
		return "The password has to have 8 to 64 characters, or none.";
	if (!s.dhcp && (!isAddress(s.address, ignored) || !isAddress(s.mask, ignored) || !isAddress(s.gateway, ignored)))
		return "A fixed address needs a valid address, mask, and gateway.";
	const bool stored = storage::setText("password", s.password) && storage::setText("hostname", s.hostname) &&
						storage::setNumber("dhcp", s.dhcp) && storage::setText("address", s.address) && storage::setText("mask", s.mask) &&
						storage::setText("gateway", s.gateway) && storage::setText("dns1", s.dns1) && storage::setText("dns2", s.dns2) &&
						storage::setText("ap_password", s.apPassword) && storage::setText("ssid", s.ssid); // the name last: it makes them count
	return stored ? "" : "The settings can't be stored.";
}

void forget() { storage::remove("ssid"); }

} // namespace network
