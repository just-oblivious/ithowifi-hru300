// SPDX-License-Identifier: GPL-3.0-or-later
#include "mqtt.h"

#include <algorithm>
#include <atomic>
#include <charconv>
#include <deque>
#include <functional>
#include <map>
#include <memory>
#include <vector>

#include <discovery.h>
#include <esp_app_desc.h>
#include <esp_log.h>
#include <esp_timer.h>
#include <freertos/FreeRTOS.h>
#include <freertos/semphr.h>
#include <freertos/task.h>
#include <json.h>
#include <mqtt_client.h>
#include <record.h>

#include "bus_task.h"
#include "control.h"
#include "memory.h"
#include "network.h"
#include "storage.h"

namespace mqtt {

namespace {

constexpr const char *kTag = "mqtt";
constexpr int64_t kSecond = 1000000;
constexpr int64_t kDiscoveryInterval = 10 * kSecond; // entities appear while the first values come in
constexpr TickType_t kBetweenEntities = pdMS_TO_TICKS(20);
constexpr const char *kStored = "mqtt";

MqttSettings current; // changed under the mutex only
SemaphoreHandle_t mutex;
TaskHandle_t task;
esp_mqtt_client_handle_t client = nullptr;
std::atomic<bool> reload{false}, connected{false}, newSession{false};
std::atomic<const char *> text{"switched off"};

class Lock {
public:
	Lock() { xSemaphoreTake(mutex, portMAX_DELAY); }
	~Lock() { xSemaphoreGive(mutex); }
};

constexpr const char *kSubscriptions[] = {"/overrides/set", "/zone/+/set", "/filter/set", "/faults/set", "/settings/set"};
constexpr int kMaxCommandSize = 512;
constexpr size_t kMaxInbox = 8;

// A message on one of our topics, and a problem that already keeps it from being carried out.
struct Message {
	std::string topic, payload;
	const char *problem = nullptr;
};
std::deque<Message> inbox; // under the mutex

constexpr uint32_t bit(hru::Part part) { return 1u << static_cast<unsigned>(part); }

struct Topic {
	const char *name;
	uint32_t parts;   // what it is made of
	int64_t interval; // at least this long between two messages
	std::string (*make)(const hru::State &); // empty: nothing to say yet
	int64_t sentAt = 0;
	size_t hash = 0;
	bool due = true;
};

template <uint8_t Node> std::string zone(const hru::State &s) {
	return s.hasZone(Node) && s.zone(Node).modeWord ? hru::json::zone(s, Node) : "";
}

using hru::Part;
using hru::json::quoted;

Topic topics[] = {
	{"device", bit(Part::Device) | bit(Part::Status), kSecond, [](const hru::State &s) { return s.device ? hru::json::device(s) : ""; }},
	// The frost valve needs a setting.
	{"status", bit(Part::Status) | bit(Part::Counters) | bit(Part::Faults) | bit(Part::Display) | bit(Part::Settings), kSecond,
		[](const hru::State &s) { return s.status ? hru::json::status(s) : ""; }},
	{"zone/house", bit(Part::Zones), kSecond, zone<hru::node::kHouse>},
	{"zone/living", bit(Part::Zones), kSecond, zone<hru::node::kLiving>},
	{"zone/sleeping", bit(Part::Zones), kSecond, zone<hru::node::kSleeping>},
	{"overrides", bit(Part::Overrides), kSecond, [](const hru::State &s) { return s.holdTime ? hru::json::overrides(s) : ""; }},
	{"remotes", bit(Part::Remotes), 5 * kSecond, [](const hru::State &s) { return s.remotes.empty() ? "" : hru::json::remotes(s); }},
	// The other settings are only on the page.
	{"settings", bit(Part::Settings), 10 * kSecond, [](const hru::State &s) {
		std::string out = hru::json::settings(s, hru::kDesiredTemperature);
		return out.size() > 2 ? out : "";
	}},
};

void setText(const char *value) {
	if (text.exchange(value) != value)
		ESP_LOGW(kTag, "%s", value);
}

const char *describe(const esp_mqtt_error_codes_t &error) {
	if (error.error_type != MQTT_ERROR_TYPE_CONNECTION_REFUSED)
		return "can't reach the broker";
	switch (error.connect_return_code) {
	case MQTT_CONNECTION_REFUSE_BAD_USERNAME:
	case MQTT_CONNECTION_REFUSE_NOT_AUTHORIZED: return "the broker refuses the username or the password";
	default: return "the broker refuses the connection";
	}
}

// Runs in the client's task, which has little stack and has to go on. publish() does the rest.
void onMessage(const esp_mqtt_event_t &event) {
	// Skips the rest of a message that is too long, and empty messages, which only remove a retained one.
	if (event.current_data_offset || !event.total_data_len)
		return;
	if (memory::isLow()) {
		ESP_LOGE(kTag, "too little memory, dropped a command");
		return;
	}
	Message m;
	m.topic.assign(event.topic, static_cast<size_t>(event.topic_len));
	if (event.total_data_len > kMaxCommandSize || event.data_len != event.total_data_len)
		m.problem = "the message is too long";
	else
		m.payload.assign(event.data, static_cast<size_t>(event.data_len));
	if (event.retain)
		m.problem = "the message is retained, so it may be old";
	{
		const Lock lock;
		if (inbox.size() >= kMaxInbox) {
			ESP_LOGE(kTag, "too many commands at once, dropped one");
			return;
		}
		inbox.push_back(std::move(m));
	}
	xTaskNotifyGive(task);
}

// Without this, a command would still wait for the next connection, which can be hours later.
void dropCommands() {
	const Lock lock;
	if (!inbox.empty())
		ESP_LOGW(kTag, "dropped %u commands that came before the connection ended", static_cast<unsigned>(inbox.size()));
	inbox.clear();
}

void onEvent(void *, esp_event_base_t, int32_t id, void *data) {
	const auto *event = static_cast<const esp_mqtt_event_t *>(data);
	switch (id) {
	case MQTT_EVENT_CONNECTED:
		connected = newSession = true;
		setText("connected");
		xTaskNotifyGive(task);
		break;
	case MQTT_EVENT_DISCONNECTED:
		if (connected.exchange(false))
			setText("lost the connection to the broker");
		dropCommands();
		break;
	case MQTT_EVENT_DATA: onMessage(*event); break;
	case MQTT_EVENT_ERROR: setText(describe(*event->error_handle)); break;
	default: break;
	}
}

// Retained, so that Home Assistant has every value right after its own restart.
bool publish(const std::string &topic, const std::string &payload, bool retain = true) {
	return esp_mqtt_client_publish(client, topic.c_str(), payload.data(), static_cast<int>(payload.size()), 0, retain) >= 0;
}

std::string addOnId() {
	std::string id = network::info().mac;
	std::erase(id, ':');
	return id.size() > 6 ? id.substr(id.size() - 6) : id;
}

void start(const MqttSettings &s) {
	static std::string availability, clientId; // the client keeps pointers to neither, but the settings struct does until init
	availability = s.base + "/availability";
	clientId = "hru300-" + addOnId();
	esp_mqtt_client_config_t config = {};
	config.broker.address.hostname = s.host.c_str();
	config.broker.address.port = s.port;
	config.broker.address.transport = MQTT_TRANSPORT_OVER_TCP;
	config.credentials.client_id = clientId.c_str();
	config.credentials.username = s.username.empty() ? nullptr : s.username.c_str();
	config.credentials.authentication.password = s.password.empty() ? nullptr : s.password.c_str();
	config.session.last_will.topic = availability.c_str();
	config.session.last_will.msg = "offline";
	config.session.last_will.retain = 1;
	config.session.keepalive = 30;
	config.network.reconnect_timeout_ms = 15000;
	config.task.stack_size = 5120;
	config.task.priority = 5;
	client = esp_mqtt_client_init(&config);
	if (!client || esp_mqtt_client_register_event(client, MQTT_EVENT_ANY, onEvent, nullptr) != ESP_OK || esp_mqtt_client_start(client) != ESP_OK)
		setText("can't start the MQTT client");
}

// Removes what the old settings have left at the broker and the new ones don't replace.
void clean(const MqttSettings &old, const MqttSettings &next) {
	if (!client || !connected)
		return;
	const bool moves = old.host != next.host || old.port != next.port;
	if (moves || old.base != next.base)
		for (const Topic &t : topics)
			publish(old.base + "/" + t.name, "");
	if (!old.discoveryPrefix.empty() && (moves || old.discoveryPrefix != next.discoveryPrefix))
		discovery::forEach(*bus::state(), {addOnId(), old.base, old.discoveryPrefix, "", ""}, [](const std::string &topic, const std::string &) {
			publish(topic, "");
			vTaskDelay(kBetweenEntities);
		});
	if (moves || old.base != next.base)
		publish(old.base + "/availability", "");
}

void stop(const MqttSettings &old, const MqttSettings &next) {
	if (!client)
		return;
	if (connected)
		publish(old.base + "/availability", "offline");
	clean(old, next);
	esp_mqtt_client_destroy(client); // stops it first
	client = nullptr;
	connected = newSession = false;
	dropCommands();
}

void report(const std::string &base, const control::Report &r) {
	publish(base + "/result", "{\"command\":" + quoted(r.command) + ",\"payload\":" + quoted(r.payload) + ",\"outcome\":\"" + r.outcome +
		"\",\"reason\":" + (r.reason.empty() ? "null" : quoted(r.reason)) + "}", false);
}

// Takes only what is there now. During a flood, more keeps coming in, and the results would never go out and fill the memory.
void takeCommands(const std::string &base) {
	std::deque<Message> messages;
	{
		const Lock lock;
		messages.swap(inbox);
	}
	for (Message &m : messages) {
		constexpr std::string_view kSet = "/set";
		if (!m.topic.starts_with(base + "/") || !m.topic.ends_with(kSet)) // sent before the base topic changed
			continue;
		std::string command = m.topic.substr(base.size() + 1, m.topic.size() - base.size() - 1 - kSet.size());
		if (m.problem)
			report(base, {command, std::move(m.payload), key(hru::Outcome::Refused), m.problem});
		else
			control::submit(control::Origin::Mqtt, 0, std::move(command), std::move(m.payload));
	}
}

void run(void *) {
	MqttSettings s;
	std::map<size_t, size_t> found; // what this session has published for each entity: the hashes of its topic and its message
	int64_t discoveryAt = 0;
	std::string availability;
	std::unique_ptr<hru::State> state;

	while (true) {
		ulTaskNotifyTake(pdTRUE, pdMS_TO_TICKS(250));
		if (reload.exchange(false)) {
			const MqttSettings before = s;
			{
				const Lock lock;
				s = current;
			}
			stop(before, s);
			setText(s.host.empty() ? "switched off" : "connecting");
		}
		if (!client && !s.host.empty() && network::info().connected)
			start(s);
		if (!connected)
			continue;

		const int64_t now = esp_timer_get_time();
		if (newSession.exchange(false)) { // the broker may have lost everything
			for (const char *topic : kSubscriptions)
				esp_mqtt_client_subscribe_single(client, (s.base + topic).c_str(), 0);
			availability.clear();
			found.clear();
			discoveryAt = now;
			for (Topic &t : topics) {
				t.due = true;
				t.hash = 0;
				t.sentAt = 0;
			}
		}
		takeCommands(s.base);
		for (const control::Report &r : control::takeReports(control::Origin::Mqtt))
			report(s.base, r);
		const uint32_t changes = bus::takeChanges();
		bool any = now >= discoveryAt;
		for (Topic &t : topics) {
			t.due |= (changes & t.parts) != 0;
			any |= t.due && (!t.sentAt || now - t.sentAt >= t.interval);
		}
		// Without answers from the fan, the values are old.
		if (const char *wanted = bus::isAnswering() ? "online" : "offline"; availability != wanted && publish(s.base + "/availability", wanted))
			availability = wanted;
		if (!any || memory::isLow())
			continue;

		state = bus::state();
		for (Topic &t : topics) {
			if (!t.due || (t.sentAt && now - t.sentAt < t.interval))
				continue;
			const std::string payload = t.make(*state);
			t.due = false;
			if (payload.empty())
				continue;
			t.sentAt = now;
			if (const size_t hash = std::hash<std::string>{}(payload); hash != t.hash) {
				if (publish(s.base + "/" + t.name, payload))
					t.hash = hash;
				else
					t.due = true;
			}
		}
		if (now >= discoveryAt && !s.discoveryPrefix.empty()) {
			const discovery::AddOn addOn = {addOnId(), s.base, s.discoveryPrefix, esp_app_get_description()->version, network::info().address, bus::isControlAllowed()};
			discovery::forEach(*state, addOn, [&](const std::string &topic, const std::string &payload) {
				const std::hash<std::string> hash;
				const auto before = found.find(hash(topic));
				if (!connected || (before != found.end() && before->second == hash(payload)))
					return;
				if (publish(topic, payload))
					found[hash(topic)] = hash(payload);
				vTaskDelay(kBetweenEntities); // leaves room for the rest of the network
			});
		}
		if (now >= discoveryAt)
			discoveryAt = now + kDiscoveryInterval;
		state.reset();
	}
}

} // namespace

void begin() {
	mutex = xSemaphoreCreateMutex();
	if (const auto stored = storage::text(kStored)) {
		Record record = unpackRecord(*stored);
		const std::string &port = record["port"];
		std::from_chars(port.data(), port.data() + port.size(), current.port);
		current.host = record["host"];
		current.username = record["username"];
		current.password = record["password"];
		current.base = record["base"];
		current.discoveryPrefix = record["prefix"];
	} else { // earlier versions stored them one by one
		current.host = storage::text("mqtt_host").value_or("");
		current.port = static_cast<uint16_t>(storage::number("mqtt_port").value_or(current.port));
		current.username = storage::text("mqtt_user").value_or("");
		current.password = storage::text("mqtt_password").value_or("");
		current.base = storage::text("mqtt_base").value_or(current.base);
		current.discoveryPrefix = storage::text("mqtt_prefix").value_or(current.discoveryPrefix);
	}
	// The client reports every attempt with several lines. status() says the same in one.
	for (const char *tag : {"mqtt_client", "transport_base", "esp-tls", "transport"})
		esp_log_level_set(tag, ESP_LOG_NONE);
	reload = true;
	// The same priority as the web server and its stream, or a client that asks for one page after the other stops all commands.
	xTaskCreatePinnedToCore(run, "publish", 6144, nullptr, 5, &task, 0);
}

const MqttSettings &settings() { return current; }

std::string store(const MqttSettings &s) {
	if (std::string problem = findProblem(s); !problem.empty())
		return problem;
	const bool stored = storage::setText(kStored, packRecord({{"host", s.host}, {"port", std::to_string(s.port)}, {"username", s.username},
		{"password", s.password}, {"base", s.base}, {"prefix", s.discoveryPrefix}}));
	{
		const Lock lock;
		current = s;
	}
	reload = true;
	xTaskNotifyGive(task);
	return stored ? "" : "The settings work until the next restart, but the add-on can't store them.";
}

bool isConnected() { return connected; }

const char *status() { return text; }

} // namespace mqtt
