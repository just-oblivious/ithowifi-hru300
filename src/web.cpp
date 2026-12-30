// SPDX-License-Identifier: GPL-3.0-or-later
#include "web.h"

#include <algorithm>
#include <atomic>
#include <cJSON.h>
#include <cinttypes>
#include <cstring>
#include <functional>
#include <memory>

#include <app_image.h>
#include <esp_app_desc.h>
#include <esp_heap_caps.h>
#include <esp_http_server.h>
#include <esp_log.h>
#include <esp_ota_ops.h>
#include <esp_timer.h>
#include <freertos/FreeRTOS.h>
#include <freertos/task.h>
#include <json.h>
#include <lwip/sockets.h>
#include <origin.h>

#include "bus_task.h"
#include "control.h"
#include "log.h"
#include "login.h"
#include "memory.h"
#include "mqtt.h"
#include "network.h"
#include "parse_json.h"
#include "recovery.h"
#include "storage.h"
#ifdef HRU_QEMU
#include "sniffer.h"
#endif

extern const char pageStart[] asm("_binary_index_html_start");
extern const char pageEnd[] asm("_binary_index_html_end");

namespace web {

namespace {

constexpr const char *kTag = "web";
constexpr size_t kMaxClients = 4;
constexpr size_t kMaxJson = 1024;
constexpr int kPatience = 3; // seconds. The server handles one request at a time, so a client that stops halfway holds up the others.
constexpr int kUploadPatience = 9; // times that. WiFi can stop for longer during an upload.
constexpr int64_t kStateInterval = 1000000; // microseconds
constexpr int64_t kSilence = 2000000; // microseconds. A page that hears nothing for longer takes the connection for lost.
constexpr int64_t kRestInterval = 200000; // microseconds
constexpr int kRest = 5; // ms
constexpr int kMaxParts = 12; // of the log and the messages in one round. The rest goes out in the next one, 100 ms later.
using hru::json::number;
using hru::json::quoted;

httpd_handle_t server = nullptr;
std::atomic<bool> newPage{false}; // a page has connected, so it needs the whole state

// The websockets of the open pages.
size_t findPages(int (&sockets)[CONFIG_LWIP_MAX_SOCKETS]) {
	size_t count = CONFIG_LWIP_MAX_SOCKETS, pages = 0;
	if (httpd_get_client_list(server, &count, sockets) != ESP_OK)
		return 0;
	for (size_t i = 0; i < count; i++)
		if (httpd_ws_get_fd_info(server, sockets[i]) == HTTPD_WS_CLIENT_WEBSOCKET)
			sockets[pages++] = sockets[i];
	return pages;
}

void closePages() {
	int sockets[CONFIG_LWIP_MAX_SOCKETS];
	for (size_t i = 0, pages = findPages(sockets); i < pages; i++)
		httpd_sess_trigger_close(server, sockets[i]);
}

std::string header(httpd_req_t *request, const char *name) {
	std::string value(httpd_req_get_hdr_value_len(request, name), '\0');
	if (!value.empty())
		httpd_req_get_hdr_value_str(request, name, value.data(), value.size() + 1);
	return value;
}

esp_err_t reply(httpd_req_t *request, const char *status, const std::string &text) {
	httpd_resp_set_status(request, status);
	httpd_resp_set_type(request, "text/plain; charset=utf-8");
	httpd_resp_send(request, text.data(), static_cast<ssize_t>(text.size()));
	return ESP_OK;
}

esp_err_t replyJson(httpd_req_t *request, const std::string &json) {
	httpd_resp_set_type(request, "application/json");
	httpd_resp_set_hdr(request, "Cache-Control", "no-store");
	return httpd_resp_send(request, json.data(), static_cast<ssize_t>(json.size()));
}

// Whether the browser used one of the add-on's own addresses.
bool isOwnHost(httpd_req_t *request) { return ::isOwnHost(header(request, "Host"), network::settings().hostname, network::settings().domains); }

bool isFromOwnPage(httpd_req_t *request) {
	return isSameOrigin(header(request, "Host"), header(request, "Origin"), network::settings().hostname, network::settings().domains);
}

bool isAllowed(httpd_req_t *request) {
	if (isFromOwnPage(request))
		return true;
	if (isOwnHost(request)) {
		ESP_LOGW(kTag, "refused a request from another website");
		reply(request, "403 Forbidden", "This request comes from another website.");
	} else {
		ESP_LOGW(kTag, "refused a request to an address that isn't allowed");
		reply(request, "403 Forbidden", "The add-on doesn't accept this address. Open the page with the IP address of the add-on or its .local name.");
	}
	return false;
}

// Whether this browser has logged in, or there is no password.
bool isOpen(httpd_req_t *request) {
	char session[48] = "";
	size_t size = sizeof session;
	if (httpd_req_get_cookie_val(request, "session", session, &size) != ESP_OK)
		session[0] = '\0';
	return login::isOpen(session);
}

// Runs an action after the answer has left.
void later(void (*action)()) {
	esp_timer_create_args_t args = {};
	args.callback = [](void *f) { reinterpret_cast<void (*)()>(f)(); };
	args.arg = reinterpret_cast<void *>(action);
	args.name = "later";
	esp_timer_handle_t timer;
	if (esp_timer_create(&args, &timer) == ESP_OK)
		esp_timer_start_once(timer, 500 * 1000);
}

// Whether a device on the access point asks for another website. Phones do that to find out if there is internet.
bool isLookingForInternet(httpd_req_t *request) {
	sockaddr_in6 own = {}; // the server listens on IPv6 as well, and an IPv4 address is then at the end
	socklen_t size = sizeof own;
	if (getsockname(httpd_req_to_sockfd(request), reinterpret_cast<sockaddr *>(&own), &size) || own.sin6_family != AF_INET6)
		return false;
	return network::isAccessPoint(own.sin6_addr.un.u32_addr[3]) && !isOwnHost(request);
}

// Sends a phone to the page. It then shows the page by itself.
esp_err_t sendToPage(httpd_req_t *request) {
	httpd_resp_set_status(request, "302 Found");
	httpd_resp_set_hdr(request, "Location", "http://192.168.4.1/");
	httpd_resp_set_hdr(request, "Cache-Control", "no-store");
	httpd_resp_sendstr(request, "Open http://192.168.4.1/"); // an iPhone needs a text
	return ESP_FAIL; // closes the connection, because phones open many
}

esp_err_t onUnknownPath(httpd_req_t *request, httpd_err_code_t) {
	if (isLookingForInternet(request))
		return sendToPage(request);
	reply(request, "404 Not Found", "There is nothing here.");
	return ESP_FAIL;
}

esp_err_t getPage(httpd_req_t *request) {
	if (isLookingForInternet(request))
		return sendToPage(request);
	httpd_resp_set_type(request, "text/html; charset=utf-8");
	httpd_resp_set_hdr(request, "Content-Security-Policy", "default-src 'self'; style-src 'unsafe-inline'; script-src 'unsafe-inline'; frame-ancestors 'none'");
	return httpd_resp_send(request, pageStart, pageEnd - pageStart - 1); // without the final zero
}

// The least stack in bytes that each task has ever had left. A task that runs out of it crashes.
std::string freeStacks() {
	std::string out = "{";
	for (const char *name : {"bus", "stream", "httpd", "network", "publish", "mqtt_task", "esp_timer", "tiT", "sys_evt", "ipc0", "ipc1"})
		if (const TaskHandle_t task = xTaskGetHandle(name))
			out += (out.size() > 1 ? ",\"" : "\"") + std::string(name) + "\":" + std::to_string(uxTaskGetStackHighWaterMark(task));
	return out + "}";
}

// What the page has to know before someone has logged in.
esp_err_t getSession(httpd_req_t *request) {
	const auto yesNo = [](bool b) { return b ? "true" : "false"; };
	return replyJson(request, std::string("{\"password\":") + yesNo(login::hasPassword()) + ",\"open\":" + yesNo(isOpen(request)) +
		",\"own_address\":" + yesNo(isOwnHost(request)) + ",\"setup\":" + std::to_string(storage::number("setup").value_or(0)) + "}");
}

esp_err_t getInfo(httpd_req_t *request) {
	const network::Info n = network::info();
	const esp_app_desc_t *app = esp_app_get_description();
	const auto yesNo = [](bool b) { return b ? "true" : "false"; };
	std::string out = "{\"version\":" + quoted(app->version) + ",\"built\":" + quoted(std::string(app->date) + " " + app->time);
	out += ",\"partition\":" + quoted(esp_ota_get_running_partition()->label);
	out += ",\"previous\":" + quoted(recovery::previousFirmware());
	out += ",\"trial\":" + std::string(yesNo(recovery::isTrial())) + ",\"trial_seconds\":" + std::to_string(recovery::trialSecondsLeft());
	out += ",\"safe_mode\":" + std::string(yesNo(recovery::isSafeMode()));
	out += ",\"bootloader_rollback\":" + std::string(yesNo(recovery::bootloaderCanRollBack()));
	out += ",\"reset_reason\":" + quoted(recovery::resetReason());
	out += ",\"uptime\":" + std::to_string(esp_timer_get_time() / 1000000);
	out += ",\"heap\":" + std::to_string(esp_get_free_heap_size()) + ",\"heap_min\":" + std::to_string(esp_get_minimum_free_heap_size());
	out += ",\"stack_free\":" + freeStacks();
	out += ",\"hostname\":" + quoted(network::settings().hostname) + ",\"migrated\":" + yesNo(network::settings().migrated);
	out += ",\"connected\":" + std::string(yesNo(n.connected)) + ",\"access_point\":" + yesNo(n.accessPoint);
	out += ",\"ssid\":" + quoted(n.ssid) + ",\"address\":" + quoted(n.address) + ",\"address6\":" + quoted(n.address6);
	out += ",\"mac\":" + quoted(n.mac) + ",\"signal\":" + std::to_string(n.signal) + ",\"bus\":" + bus::diagnostics() + "}";
	return replyJson(request, out);
}

std::string zones(const hru::State &s) {
	using namespace hru;
	return "{\"house\":" + json::zone(s, node::kHouse) + ",\"living\":" + json::zone(s, node::kLiving) + ",\"sleeping\":" + json::zone(s, node::kSleeping) + "}";
}

// Everything that is known about the unit. Sent in parts, because one text needs several times its own size while it grows.
esp_err_t getState(httpd_req_t *request) {
	const auto state = bus::state();
	using namespace hru;
	httpd_resp_set_type(request, "application/json");
	httpd_resp_set_hdr(request, "Cache-Control", "no-store");
	const auto send = [&](const std::string &text) { return httpd_resp_send_chunk(request, text.data(), static_cast<ssize_t>(text.size())) == ESP_OK; };
	if (!send("{\"device\":" + json::device(*state)) || !send(",\"status\":" + json::status(*state)) || !send(",\"zones\":" + zones(*state)) ||
		!send(",\"overrides\":" + json::overrides(*state)) || !send(",\"remotes\":" + json::remotes(*state)))
		return ESP_FAIL;
	std::string out = ",\"settings\":{";
	bool any = false;
	for (const SettingInfo &info : settingList()) {
		const std::string one = json::settings(*state, info.index); // in braces, which are empty for an unknown setting
		if (one.size() <= 2)
			continue;
		if (any)
			out += ',';
		any = true;
		out.append(one, 1, one.size() - 2);
		if (out.size() < 1200)
			continue;
		if (!send(out))
			return ESP_FAIL;
		out.clear();
	}
	if (!send(out + "}}"))
		return ESP_FAIL;
	return httpd_resp_send_chunk(request, nullptr, 0);
}

// All settings with their explanation, in the order of the page. Sent in parts, because it is long.
esp_err_t getSettings(httpd_req_t *request) {
	const auto state = bus::state();
	httpd_resp_set_type(request, "application/json");
	httpd_resp_set_hdr(request, "Cache-Control", "no-store");
	std::string out = "[";
	for (const hru::SettingInfo &info : hru::settingList()) {
		const hru::Setting &s = state->settings[info.index];
		std::string value;
		if (s.known)
			value = ",\"value\":" + number(s.value) + ",\"min\":" + number(s.low) + ",\"max\":" + number(s.high) + ",\"step\":" + number(s.step);
		out += "{\"index\":" + std::to_string(info.index) + ",\"group\":" + quoted(name(info.group)) + ",\"key\":" + quoted(info.key) + ",\"name\":" + quoted(info.name) + ",\"unit\":" + quoted(info.unit) +
			",\"effect\":" + quoted(info.effect) + ",\"writable\":" + (info.writable ? "true" : "false") + value + "}";
		out += &info == &hru::settingList().back() ? "]" : ",";
		if (out.size() < 1200 && out.back() != ']')
			continue;
		if (httpd_resp_send_chunk(request, out.data(), static_cast<ssize_t>(out.size())) != ESP_OK)
			return ESP_FAIL;
		out.clear();
	}
	return httpd_resp_send_chunk(request, nullptr, 0);
}

// The registers of the RF bridge that the command registers/read has found. Sent in parts, because it is long.
esp_err_t getRegisters(httpd_req_t *request) {
	httpd_resp_set_type(request, "application/json");
	httpd_resp_set_hdr(request, "Cache-Control", "no-store");
	std::string out = "[";
	for (const hru::RegisterBlock &block : bus::registers()) {
		if (out != "[")
			out += ',';
		out += hru::json::registers(block);
		if (out.size() < 1200)
			continue;
		if (httpd_resp_send_chunk(request, out.data(), static_cast<ssize_t>(out.size())) != ESP_OK)
			return ESP_FAIL;
		out.clear();
	}
	out += ']';
	if (httpd_resp_send_chunk(request, out.data(), static_cast<ssize_t>(out.size())) != ESP_OK)
		return ESP_FAIL;
	return httpd_resp_send_chunk(request, nullptr, 0);
}

// The messages since the start, one per line: milliseconds, 1 if it is valid, and the bytes.
esp_err_t getFirstMessages(httpd_req_t *request) {
	httpd_resp_set_type(request, "text/tab-separated-values");
	httpd_resp_set_hdr(request, "Cache-Control", "no-store");
	std::string out;
	const MessageBuffer *first = bus::firstMessages();
	MessageBuffer::Message m;
	for (size_t position = 0; first && first->next(position, m);) {
		char text[16];
		snprintf(text, sizeof text, "%" PRIu32 "\t%d\t", m.milliseconds, m.valid);
		out += text;
		for (uint8_t b : m.bytes) {
			snprintf(text, sizeof text, "%02X", b);
			out += text;
		}
		out += '\n';
		if (out.size() > 2000) {
			if (httpd_resp_send_chunk(request, out.data(), static_cast<ssize_t>(out.size())) != ESP_OK)
				return ESP_FAIL;
			out.clear();
		}
	}
	if (!out.empty() && httpd_resp_send_chunk(request, out.data(), static_cast<ssize_t>(out.size())) != ESP_OK)
		return ESP_FAIL;
	return httpd_resp_send_chunk(request, nullptr, 0);
}

// Reads a JSON body. The content type keeps out forms of other websites. Without JSON, the handler has to return the result, which
// closes the connection if the body doesn't arrive. The web server would otherwise wait for the rest once more.
std::pair<Json, esp_err_t> readJson(httpd_req_t *request) {
	Json json(nullptr, cJSON_Delete);
	if (!isAllowed(request))
		return {std::move(json), ESP_OK};
	std::string body(std::min(request->content_len, kMaxJson), '\0');
	for (size_t size = 0; size < body.size();) {
		const int n = httpd_req_recv(request, body.data() + size, body.size() - size);
		if (n <= 0)
			return {std::move(json), ESP_FAIL};
		size += static_cast<size_t>(n);
	}
	if (header(request, "Content-Type") == "application/json" && body.size() == request->content_len)
		json = parseJson(body);
	if (!json)
		reply(request, "400 Bad Request", "The request isn't valid JSON.");
	return {std::move(json), ESP_OK};
}

std::string textOf(const cJSON *json, const char *name) {
	const char *value = cJSON_GetStringValue(cJSON_GetObjectItem(json, name));
	return value ? value : "";
}

// An empty session makes the browser forget it.
esp_err_t replySession(httpd_req_t *request, const std::string &session, const char *text) {
	const std::string cookie = "session=" + session + "; Path=/; HttpOnly; SameSite=Strict; Max-Age=" + (session.empty() ? "0" : "2592000"); // 30 days
	httpd_resp_set_hdr(request, "Set-Cookie", cookie.c_str());
	return reply(request, "200 OK", text);
}

esp_err_t postLogin(httpd_req_t *request) {
	const auto [json, result] = readJson(request);
	if (!json)
		return result;
	std::string session;
	if (const std::string problem = login::logIn(textOf(json.get(), "password"), session); !problem.empty())
		return reply(request, "403 Forbidden", problem);
	return replySession(request, session, "");
}

esp_err_t postLogout(httpd_req_t *request) { return isAllowed(request) ? replySession(request, "", "") : ESP_OK; }

esp_err_t postPassword(httpd_req_t *request) {
	const auto [json, result] = readJson(request);
	if (!json)
		return result;
	if (!cJSON_IsString(cJSON_GetObjectItem(json.get(), "new")))
		return reply(request, "400 Bad Request", "Send \"new\", and \"old\" if there is a password.");
	const std::string next = textOf(json.get(), "new");
	std::string session;
	if (const std::string problem = login::change(textOf(json.get(), "old"), next, session); !problem.empty())
		return reply(request, "400 Bad Request", problem);
	closePages(); // they connect again, but only with the new password
	return replySession(request, session, next.empty() ? "The page no longer has a password." : "The page now has a password.");
}

// How far the user has come: 1 after the notice, 2 at the end.
esp_err_t postSetup(httpd_req_t *request) {
	const auto [json, result] = readJson(request);
	if (!json)
		return result;
	const cJSON *step = cJSON_GetObjectItem(json.get(), "step");
	if (!cJSON_IsNumber(step) || step->valueint < 0 || step->valueint > 2)
		return reply(request, "400 Bad Request", "Send \"step\" as 0, 1, or 2.");
	return storage::setNumber("setup", static_cast<uint32_t>(step->valueint)) ? reply(request, "200 OK", "") : reply(request, "500 Internal Server Error", "The add-on can't store this.");
}

esp_err_t postBus(httpd_req_t *request) {
	const auto [json, result] = readJson(request);
	if (!json)
		return result;
	if (const cJSON *control = cJSON_GetObjectItem(json.get(), "control"); cJSON_IsBool(control)) {
		const bool allowed = cJSON_IsTrue(control);
		if (!bus::allowControl(allowed))
			return reply(request, "409 Conflict", "The add-on hasn't found an HRU ECO 300 with a firmware that it knows.");
		return reply(request, "200 OK", allowed ? "Overrides and settings are on." : "Overrides and settings are off. Overrides that are on end after their hold time. Changed settings stay.");
	}
	if (const cJSON *limit = cJSON_GetObjectItem(json.get(), "demand_limit")) {
		if (!cJSON_IsNumber(limit) || limit->valueint < 0 || !bus::setDemandLimit(static_cast<uint32_t>(limit->valueint)))
			return reply(request, "400 Bad Request", "Enter 0 to 1440 minutes.");
		return reply(request, "200 OK", "Stored.");
	}
	if (const cJSON *injection = cJSON_GetObjectItem(json.get(), "injection"); cJSON_IsBool(injection)) {
		bus::allowInjection(cJSON_IsTrue(injection));
		return reply(request, "200 OK", "");
	}
	const cJSON *reading = cJSON_GetObjectItem(json.get(), "reading");
	if (!cJSON_IsBool(reading))
		return reply(request, "400 Bad Request", "Send \"reading\", \"control\", or \"injection\" as true or false, or \"demand_limit\" in minutes.");
	bus::setReading(cJSON_IsTrue(reading));
	return reply(request, "200 OK", "");
}

esp_err_t postFirmware(httpd_req_t *request) {
	const auto [json, result] = readJson(request);
	if (!json)
		return result;
	const char *action = cJSON_GetStringValue(cJSON_GetObjectItem(json.get(), "action"));
	const std::string_view name = action ? action : "";
	if (name == "keep") {
		recovery::keep();
		return reply(request, "200 OK", "This firmware stays.");
	}
	if (name == "previous") {
		if (recovery::previousFirmware().empty())
			return reply(request, "409 Conflict", "There is no other firmware that can start.");
		later(recovery::startPrevious);
		return reply(request, "200 OK", "Starting the previous firmware.");
	}
	if (name == "restart") {
		later(recovery::restart);
		return reply(request, "200 OK", "Restarting.");
	}
	if (name == "clear") {
		later(recovery::clearSettings);
		return reply(request, "200 OK", "Clearing all settings of the add-on.");
	}
	return reply(request, "400 Bad Request", "Unknown action.");
}

// Without the password. The page only needs to know whether there is one.
esp_err_t getWifi(httpd_req_t *request) {
	const network::Settings &s = network::settings();
	const auto yesNo = [](bool b) { return std::string(b ? "true" : "false"); };
	std::string out = "{\"ssid\":" + quoted(s.ssid) + ",\"has_password\":" + yesNo(!s.password.empty()) + ",\"hostname\":" + quoted(s.hostname) +
		",\"migrated\":" + yesNo(s.migrated) + ",\"dhcp\":" + yesNo(s.dhcp) + ",\"address\":" + quoted(s.address) + ",\"mask\":" + quoted(s.mask) +
		",\"gateway\":" + quoted(s.gateway) + ",\"dns1\":" + quoted(s.dns1) + ",\"dns2\":" + quoted(s.dns2) + ",\"domains\":" + quoted(s.domains);
	const auto networks = network::found();
	out += ",\"searching\":" + yesNo(!networks) + ",\"networks\":[";
	if (networks)
		for (const network::Network &n : *networks)
			out += (out.back() == '[' ? "" : ",") + ("{\"ssid\":" + quoted(n.ssid)) + ",\"signal\":" + std::to_string(n.signal) + ",\"open\":" + yesNo(n.open) + "}";
	return replyJson(request, out + "]}");
}

esp_err_t postWifi(httpd_req_t *request) {
	const auto [json, result] = readJson(request);
	if (!json)
		return result;
	const auto text = [&](const char *name) { return textOf(json.get(), name); };
	if (cJSON_IsTrue(cJSON_GetObjectItem(json.get(), "search")))
		return network::startSearch() ? reply(request, "200 OK", "") : reply(request, "409 Conflict", "The add-on can't look for networks now. Try again in a moment.");
	if (cJSON_IsTrue(cJSON_GetObjectItem(json.get(), "forget"))) {
		network::forget();
	} else {
		const network::Settings &old = network::settings();
		network::Settings s = old;
		s.ssid = text("ssid");
		// Without a password in the request, the old one stays, but only for the same network.
		if (cJSON_GetObjectItem(json.get(), "password"))
			s.password = text("password");
		else if (s.ssid != old.ssid)
			return reply(request, "400 Bad Request", "Enter the password of this network.");
		if (cJSON_GetObjectItem(json.get(), "hostname"))
			s.hostname = text("hostname");
		if (cJSON_GetObjectItem(json.get(), "domains"))
			s.domains = text("domains");
		s.dhcp = !cJSON_IsFalse(cJSON_GetObjectItem(json.get(), "dhcp"));
		s.address = text("address");
		s.mask = text("mask");
		s.gateway = text("gateway");
		s.dns1 = text("dns1");
		s.dns2 = text("dns2");
		if (const std::string problem = network::store(s); !problem.empty())
			return reply(request, "400 Bad Request", problem);
	}
	later(recovery::restart);
	return reply(request, "200 OK", "Stored. The add-on restarts.");
}

// Without the password. The page only needs to know whether there is one.
esp_err_t getMqtt(httpd_req_t *request) {
	const MqttSettings &s = mqtt::settings();
	return replyJson(request, "{\"host\":" + quoted(s.host) + ",\"port\":" + std::to_string(s.port) + ",\"username\":" + quoted(s.username) +
		",\"has_password\":" + (s.password.empty() ? "false" : "true") + ",\"base\":" + quoted(s.base) + ",\"prefix\":" + quoted(s.discoveryPrefix) +
		",\"connected\":" + (mqtt::isConnected() ? "true" : "false") + ",\"status\":" + quoted(mqtt::status()) + "}");
}

esp_err_t postMqtt(httpd_req_t *request) {
	const auto [json, result] = readJson(request);
	if (!json)
		return result;
	if (recovery::isSafeMode())
		return reply(request, "409 Conflict", "MQTT is off after several crashes. Restart the add-on first.");
	MqttSettings s;
	const auto text = [&](const char *name, std::string &to) {
		if (const char *value = cJSON_GetStringValue(cJSON_GetObjectItem(json.get(), name)))
			to = value;
	};
	text("host", s.host);
	text("username", s.username);
	text("base", s.base);
	text("prefix", s.discoveryPrefix);
	if (const cJSON *port = cJSON_GetObjectItem(json.get(), "port"))
		s.port = cJSON_IsNumber(port) && port->valueint > 0 && port->valueint <= 0xFFFF ? static_cast<uint16_t>(port->valueint) : 0;
	// Without a password in the request, the old one stays. It never goes to another broker or user, because the page can't show it.
	const MqttSettings &old = mqtt::settings();
	if (cJSON_GetObjectItem(json.get(), "password"))
		text("password", s.password);
	else if (s.host == old.host && s.port == old.port && s.username == old.username)
		s.password = old.password;
	else if (!old.password.empty() && !s.username.empty())
		return reply(request, "400 Bad Request", "Enter the password again for another broker or username.");
	if (const std::string problem = mqtt::store(s); !problem.empty())
		return reply(request, "400 Bad Request", problem);
	return reply(request, "200 OK", s.host.empty() ? "MQTT is switched off." : "Stored.");
}

// Reads a part of the body. 0 or less if nothing comes for too long or the connection is gone.
int receive(httpd_req_t *request, char *to, size_t size) {
	int n = HTTPD_SOCK_ERR_TIMEOUT;
	for (int patience = kUploadPatience; n == HTTPD_SOCK_ERR_TIMEOUT && patience > 0; patience--)
		n = httpd_req_recv(request, to, size);
	return n;
}

// The body is the firmware itself. It doesn't have to be this one, because going back to ithowifi has to work. But it needs the
// description of the app that ESP-IDF adds since version 3.3.
esp_err_t postUpdate(httpd_req_t *request) {
	if (!isAllowed(request))
		return ESP_OK;
	if (header(request, "Content-Type") != "application/octet-stream")
		return reply(request, "415 Unsupported Media Type", "Send the firmware as application/octet-stream.");
	// The upload replaces the previous firmware, so make sure first that this one works.
	if (recovery::isTrial())
		return reply(request, "409 Conflict", "Keep this firmware first. Until then the previous one is the way back.");
	const esp_partition_t *target = esp_ota_get_next_update_partition(nullptr);
	if (!target || request->content_len == 0 || request->content_len > target->size)
		return reply(request, "413 Content Too Large", "The firmware doesn't fit.");

	// The first write erases the start of the previous firmware, so look first at what this is.
	constexpr size_t kBlock = 4096;
	const std::unique_ptr<char[]> buffer(new char[kBlock]);
	size_t left = request->content_len, filled = 0;
	while (left > 0 && filled < kAppImageStart) {
		const int n = receive(request, buffer.get() + filled, std::min(left, kBlock - filled));
		if (n <= 0)
			return ESP_FAIL;
		filled += static_cast<size_t>(n);
		left -= static_cast<size_t>(n);
	}
	if (!isAppImage(reinterpret_cast<const uint8_t *>(buffer.get()), filled))
		return reply(request, "400 Bad Request", "This file isn't firmware for the add-on. Nothing has changed.");

	const bool wasReading = bus::isReading();
	bus::setReading(false);
	recovery::checkPreviousAgain();
	ESP_LOGW(kTag, "update of %u bytes", static_cast<unsigned>(request->content_len));
	esp_ota_handle_t handle = 0;
	esp_err_t result = esp_ota_begin(target, OTA_WITH_SEQUENTIAL_WRITES, &handle);
	const bool begun = result == ESP_OK;
	if (begun)
		result = esp_ota_write(handle, buffer.get(), filled);
	while (result == ESP_OK && left > 0) {
		const int n = receive(request, buffer.get(), std::min(left, kBlock));
		if (n <= 0) {
			result = ESP_ERR_TIMEOUT;
			break;
		}
		result = esp_ota_write(handle, buffer.get(), static_cast<size_t>(n));
		left -= static_cast<size_t>(n);
	}
	if (result == ESP_OK)
		result = esp_ota_end(handle); // verifies the image
	else if (begun)
		esp_ota_abort(handle);
	if (result == ESP_OK)
		result = esp_ota_set_boot_partition(target);
	if (result != ESP_OK) {
		ESP_LOGE(kTag, "update failed: %s", esp_err_to_name(result));
		bus::setReading(wasReading);
		httpd_resp_set_hdr(request, "Connection", "close");
		reply(request, "400 Bad Request", std::string("The update failed: ") + esp_err_to_name(result));
		return left ? ESP_FAIL : ESP_OK; // closes the connection if the rest of the upload is still coming
	}
	ESP_LOGW(kTag, "update done, restarting");
	later(recovery::restart);
	return reply(request, "200 OK", "The update is done. The add-on restarts.");
}

// A page sends its commands with the names and messages of MQTT: {"id":1,"command":"zone/living","payload":"{\"mode\":\"low\"}"}
esp_err_t onSocket(httpd_req_t *request) {
	if (request->method == HTTP_GET) { // the handshake is done, and an error closes the connection before anything is sent
		if (!isFromOwnPage(request) || !isOpen(request))
			return ESP_FAIL;
		newPage = true;
		return ESP_OK;
	}
	httpd_ws_frame_t frame = {};
	if (httpd_ws_recv_frame(request, &frame, 0) != ESP_OK || frame.len > kMaxJson) // only the length
		return ESP_FAIL;
	std::string body(frame.len, '\0');
	frame.payload = reinterpret_cast<uint8_t *>(body.data());
	if (!body.empty() && httpd_ws_recv_frame(request, &frame, body.size()) != ESP_OK)
		return ESP_FAIL;
	const Json json = parseJson(body);
	const cJSON *id = cJSON_GetObjectItem(json.get(), "id");
	const char *command = cJSON_GetStringValue(cJSON_GetObjectItem(json.get(), "command"));
	const char *payload = cJSON_GetStringValue(cJSON_GetObjectItem(json.get(), "payload"));
	const bool validId = cJSON_IsNumber(id) && id->valuedouble >= 0 && id->valuedouble <= UINT32_MAX;
	if (frame.type != HTTPD_WS_TYPE_TEXT || !validId || !command || !payload)
		return ESP_OK;
	if (!memory::isLow() && control::submit(control::Origin::Page, static_cast<uint32_t>(id->valuedouble), command, payload))
		return ESP_OK;
	ESP_LOGE(kTag, "too many commands at once, closed the connection of that page");
	return ESP_FAIL; // the page then stops waiting for its results
}

// The next part of what is new, and whether there is more. A full log in one text needs more memory than the add-on has in one
// piece. With wholeLog, a page replaces the lines that it has.
std::string logAndTraffic(uint32_t &logNumber, uint32_t &busNumber, bool wholeLog, bool &more) {
	constexpr size_t kLines = 10, kMessages = 25;
	if (wholeLog)
		logNumber = 0;
	const auto lines = eventlog::since(logNumber, kLines);
	const auto messages = bus::traffic(busNumber, kMessages);
	more = lines.size() == kLines || messages.size() == kMessages;
	if (lines.empty() && messages.empty())
		return "";
	std::string out = std::string("{\"whole_log\":") + (wholeLog ? "true" : "false") + ",\"log\":[";
	for (const std::string &line : lines)
		out += (out.back() == '[' ? "" : ",") + quoted(line);
	out += "],\"bus\":[";
	for (const bus::Traffic &m : messages) {
		char head[40];
		snprintf(head, sizeof head, "%s[%" PRIu32 ",%d,\"", out.back() == '[' ? "" : ",", m.milliseconds, m.valid + m.own); // 0: damaged, 1: whole, 2: from the add-on
		out += head;
		for (uint8_t b : m.bytes) {
			char text[3];
			snprintf(text, sizeof text, "%02X", b);
			out += text;
		}
		out += "\"]";
	}
	return out + "]}";
}

struct Part {
	const char *name;
	std::string (*make)(const hru::State &);
	size_t hash = 0;
};
Part parts[] = {
	{"device", hru::json::device},
	{"status", hru::json::status},
	{"zones", zones},
	{"overrides", hru::json::overrides},
	// Counts down every second. On its own, so that the page doesn't draw everything again.
	{"hold_left", [](const hru::State &s) {
		const auto left = s.holdLeft(static_cast<hru::Time>(esp_timer_get_time()));
		return left ? std::to_string(*left) : std::string("null");
	}},
	{"remotes", hru::json::remotes},
	// What the page needs to know right away. The rest is in /api/info.
	{"addon", [](const hru::State &) {
		return std::string("{\"control\":") + (bus::isControlAllowed() ? "true" : "false") + ",\"answering\":" + (bus::isAnswering() ? "true" : "false") + "}";
	}},
};

// The parts of the state that have changed, or all of them. Empty when there are none.
std::string stateChanges(bool all) {
	const auto state = bus::state();
	std::string out = "{\"state\":{";
	for (Part &p : parts) {
		const std::string text = p.make(*state);
		const size_t hash = std::hash<std::string>{}(text);
		if (!all && hash == p.hash)
			continue;
		p.hash = hash;
		out += (out.back() == '{' ? "\"" : ",\"") + std::string(p.name) + "\":" + text;
	}
	return out.back() == '{' ? "" : out + "}}";
}

std::string results() {
	const auto reports = control::takeReports(control::Origin::Page);
	std::string out;
	for (const control::Report &r : reports)
		out += (out.empty() ? "{\"results\":[" : ",") + std::string("{\"id\":") + std::to_string(r.id) + ",\"outcome\":\"" + r.outcome +
			"\",\"reason\":" + quoted(r.reason) + "}";
	return out.empty() ? out : out + "]}";
}

// Sends a text to every open page, and waits until that is done.
void sendToPages(std::string &text) {
	struct Work {
		httpd_ws_frame_t frame;
		TaskHandle_t from;
	} work = {{}, xTaskGetCurrentTaskHandle()};
	work.frame.type = HTTPD_WS_TYPE_TEXT;
	work.frame.payload = reinterpret_cast<uint8_t *>(text.data());
	work.frame.len = text.size();
	// In the task of the web server. For any other task, a socket can meanwhile belong to a new connection, and the text would end up
	// in its handshake.
	const auto send = [](void *arg) {
		Work &w = *static_cast<Work *>(arg);
		int sockets[CONFIG_LWIP_MAX_SOCKETS];
		for (size_t i = 0, pages = findPages(sockets); i < pages; i++)
			if (httpd_ws_send_frame_async(server, sockets[i], &w.frame) != ESP_OK)
				shutdown(sockets[i], SHUT_RDWR); // the web server then closes it
		xTaskNotifyGive(w.from);
	};
	if (httpd_queue_work(server, send, &work) == ESP_OK)
		ulTaskNotifyTake(pdTRUE, portMAX_DELAY);
}

// Sends what is new to every open page.
void stream(void *) {
	uint32_t logNumber = 0, busNumber = 0;
	int64_t stateAt = 0, sentAt = 0;
	while (true) {
		vTaskDelay(pdMS_TO_TICKS(100));
		if (memory::isLow())
			continue;
		const std::string finished = results(); // also without a page, or they would pile up
		// Before the search for pages. A page that connects in between then gets the whole state the next time.
		const bool all = newPage.exchange(false);
		int sockets[CONFIG_LWIP_MAX_SOCKETS];
		if (!findPages(sockets)) {
			if (all)
				newPage = true;
			continue;
		}
		const auto send = [&](std::string text) {
			if (text.empty())
				return;
			sentAt = esp_timer_get_time();
			sendToPages(text);
		};
		if (const int64_t now = esp_timer_get_time(); all || !finished.empty() || now - stateAt >= kStateInterval) {
			stateAt = now;
			send(stateChanges(all));
		}
		send(finished); // after the state, so that a page already has the new values
		bool more = true;
		for (int part = 0; more && part < kMaxParts && !memory::isLow(); part++)
			send(logAndTraffic(logNumber, busNumber, all && part == 0, more));
		if (esp_timer_get_time() - sentAt >= kSilence)
			send("{}");
	}
}

#ifdef HRU_QEMU
// Plays back messages as if the sniffer had read them. The body has one message in hexadecimal per line.
esp_err_t postSniffer(httpd_req_t *request) {
	std::string body(request->content_len, '\0');
	for (size_t size = 0; size < body.size();) {
		const int n = httpd_req_recv(request, body.data() + size, body.size() - size);
		if (n <= 0)
			return ESP_FAIL;
		size += static_cast<size_t>(n);
	}
	std::vector<uint8_t> bytes;
	for (size_t i = 0; i < body.size(); i++) {
		if (body[i] != '\n') {
			bytes.push_back(static_cast<uint8_t>(strtoul(body.substr(i, 2).c_str(), nullptr, 16)));
			i++;
			continue;
		}
		while (!sniffer::feed(bytes))
			vTaskDelay(1);
		bytes.clear();
	}
	return reply(request, "200 OK", "");
}
#endif

using Handler = esp_err_t (*)(httpd_req_t *);

// For everyone, also without the password.
void addOpen(const char *path, httpd_method_t method, Handler handler) {
	httpd_uri_t uri = {};
	uri.uri = path;
	uri.method = method;
	uri.handler = handler;
	ESP_ERROR_CHECK(httpd_register_uri_handler(server, &uri));
}

void add(const char *path, httpd_method_t method, Handler handler) {
	httpd_uri_t uri = {};
	uri.uri = path;
	uri.method = method;
	uri.user_ctx = reinterpret_cast<void *>(handler);
	uri.handler = [](httpd_req_t *request) {
		if (request->method == HTTP_GET && memory::isLow()) {
			reply(request, "503 Service Unavailable", "The add-on is too busy. Try again in a moment.");
			return ESP_FAIL; // closes the connection, which frees its memory
		}
		return isOpen(request) ? reinterpret_cast<Handler>(request->user_ctx)(request) : reply(request, "401 Unauthorized", "Log in first.");
	};
	ESP_ERROR_CHECK(httpd_register_uri_handler(server, &uri));
}

// Reads for the web server, with a short rest five times a second. Clients that never stop sending would otherwise use all the time
// of this core. The idle task then doesn't run, and the watchdog restarts the add-on.
int receiveWithRest(httpd_handle_t, int socket, char *buffer, size_t size, int flags) {
	static int64_t restedAt = 0; // only the task of the web server reads
	if (esp_timer_get_time() - restedAt >= kRestInterval) {
		vTaskDelay(pdMS_TO_TICKS(kRest));
		restedAt = esp_timer_get_time();
	}
	const int n = recv(socket, buffer, size, flags);
	if (n >= 0)
		return n;
	return errno == EAGAIN || errno == EINTR ? HTTPD_SOCK_ERR_TIMEOUT : HTTPD_SOCK_ERR_FAIL;
}

} // namespace

void begin() {
	httpd_config_t config = HTTPD_DEFAULT_CONFIG();
	config.stack_size = 10240;
	config.max_uri_handlers = 24;
	config.max_open_sockets = kMaxClients + 3;
	config.lru_purge_enable = true;
	config.core_id = 0;
	config.recv_wait_timeout = kPatience;
	config.open_fn = [](httpd_handle_t handle, int socket) { return httpd_sess_set_recv_override(handle, socket, receiveWithRest); };
	ESP_ERROR_CHECK(httpd_start(&server, &config));
	esp_log_level_set("httpd_uri", ESP_LOG_ERROR); // it warns about every unknown path
	httpd_register_err_handler(server, HTTPD_404_NOT_FOUND, onUnknownPath);
	addOpen("/", HTTP_GET, getPage);
	addOpen("/api/session", HTTP_GET, getSession);
	addOpen("/api/login", HTTP_POST, postLogin);
	addOpen("/api/logout", HTTP_POST, postLogout);
	add("/api/password", HTTP_POST, postPassword);
	add("/api/setup", HTTP_POST, postSetup);
	add("/api/info", HTTP_GET, getInfo);
	add("/api/state", HTTP_GET, getState);
	add("/api/bus", HTTP_POST, postBus);
	add("/api/bus/first", HTTP_GET, getFirstMessages);
	add("/api/settings", HTTP_GET, getSettings);
	add("/api/registers", HTTP_GET, getRegisters);
	add("/api/firmware", HTTP_POST, postFirmware);
	add("/api/wifi", HTTP_GET, getWifi);
	add("/api/wifi", HTTP_POST, postWifi);
	add("/api/mqtt", HTTP_GET, getMqtt);
	add("/api/mqtt", HTTP_POST, postMqtt);
	add("/update", HTTP_POST, postUpdate);
#ifdef HRU_QEMU
	addOpen("/sniffer", HTTP_POST, postSniffer);
#endif
	httpd_uri_t socket = {};
	socket.uri = "/ws";
	socket.method = HTTP_GET;
	socket.handler = onSocket;
	socket.is_websocket = true;
	ESP_ERROR_CHECK(httpd_register_uri_handler(server, &socket));
	xTaskCreatePinnedToCore(stream, "stream", 6144, nullptr, config.task_priority, nullptr, 0); // or constant requests stop all results
}

} // namespace web
