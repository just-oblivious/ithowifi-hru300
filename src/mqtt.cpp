// SPDX-License-Identifier: GPL-3.0-or-later
#include "mqtt.h"

#include <algorithm>
#include <atomic>
#include <cJSON.h>
#include <deque>
#include <functional>
#include <map>
#include <memory>
#include <vector>

#include <client.h>
#include <commands.h>
#include <discovery.h>
#include <esp_app_desc.h>
#include <esp_log.h>
#include <esp_timer.h>
#include <freertos/FreeRTOS.h>
#include <freertos/semphr.h>
#include <freertos/task.h>
#include <json.h>
#include <mqtt_client.h>

#include "bus_task.h"
#include "network.h"
#include "storage.h"

namespace mqtt {

namespace {

constexpr const char *kTag = "mqtt";
constexpr int64_t kSecond = 1000000;
constexpr int64_t kDiscoveryInterval = 10 * kSecond; // entities appear while the first values come in
constexpr TickType_t kBetweenEntities = pdMS_TO_TICKS(20);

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

// A command that waits for its results. One message can need several commands.
struct Pending {
	std::string command, payload;
	std::vector<uint32_t> ids;
	hru::Result result;
};
std::vector<Pending> pending; // used by the task only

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
	return s.duoZone && s.zone(Node).modeWord ? hru::json::zone(s, Node) : "";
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
	{"settings", bit(Part::Settings), 10 * kSecond, [](const hru::State &s) {
		std::string out = hru::json::settings(s);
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
}

void report(const std::string &base, const std::string &command, const std::string &payload, const char *outcome, const std::string &reason) {
	// Something may send the same command every minute, so only a problem is worth a line in the log.
	if (!reason.empty())
		ESP_LOGW(kTag, "%s %s: %s, %s", command.c_str(), payload.c_str(), outcome, reason.c_str());
	publish(base + "/result", "{\"command\":" + quoted(command) + ",\"payload\":" + quoted(payload) + ",\"outcome\":\"" + outcome +
		"\",\"reason\":" + (reason.empty() ? "null" : quoted(reason)) + "}", false);
}

// False when the message isn't a JSON object.
bool readFields(const std::string &payload, std::vector<commands::Field> &out) {
	const std::unique_ptr<cJSON, decltype(&cJSON_Delete)> json(cJSON_ParseWithLength(payload.data(), payload.size()), cJSON_Delete);
	if (!cJSON_IsObject(json.get()))
		return false;
	const cJSON *item;
	cJSON_ArrayForEach(item, json.get()) {
		using Kind = commands::Field::Kind;
		const Kind kind = cJSON_IsNumber(item) ? Kind::Number : cJSON_IsNull(item) ? Kind::Null : cJSON_IsString(item) ? Kind::Text : Kind::Other;
		out.push_back({item->string, kind, item->valuedouble, kind == Kind::Text ? item->valuestring : ""});
	}
	return true;
}

// These start the commands of a message. Empty when that worked, else why not.
std::string startZone(const std::string &payload, uint8_t node, std::vector<uint32_t> &ids) {
	std::vector<commands::Field> fields;
	if (!readFields(payload, fields))
		return "the message isn't a JSON object";
	commands::Zone wanted;
	if (std::string problem = commands::parse(fields, node, wanted); !problem.empty())
		return problem;
	if (wanted.timer)
		ids.push_back(bus::setTimer(node, *wanted.timer));
	if (wanted.mode)
		ids.push_back(bus::setMode(node, *wanted.mode));
	if (wanted.changesDemand)
		ids.push_back(bus::setDemand(node, wanted.demand));
	return "";
}

std::string startOverrides(const std::string &payload, std::vector<uint32_t> &ids) {
	if (payload == "release") {
		ids.push_back(bus::releaseOverrides());
	} else {
		std::vector<commands::Field> fields;
		if (!readFields(payload, fields))
			return "the message isn't a JSON object";
		commands::Overrides wanted;
		if (std::string problem = commands::parse(fields, wanted); !problem.empty())
			return problem;
		if (!wanted.set.empty())
			ids.push_back(bus::setOverrides(std::move(wanted.set), wanted.hold));
		for (const uint8_t i : wanted.release)
			ids.push_back(bus::releaseOverride(i));
	}
	return "";
}

std::string startSetting(const std::string &payload, std::vector<uint32_t> &ids) {
	std::vector<commands::Field> fields;
	if (!readFields(payload, fields))
		return "the message isn't a JSON object";
	const auto state = bus::state();
	commands::SettingWrite wanted;
	if (std::string problem = commands::parse(fields, state->settings, wanted); !problem.empty())
		return problem;
	ids.push_back(bus::writeSetting(wanted.index, wanted.value));
	return "";
}

std::string startReset(const std::string &command, const std::string &payload, std::vector<uint32_t> &ids) {
	const bool filter = command == "filter";
	if (filter && payload == "cleaned")
		ids.push_back(bus::resetFilter(hru::FilterAction::Cleaned));
	else if (filter && payload == "replaced")
		ids.push_back(bus::resetFilter(hru::FilterAction::Replaced));
	else if (!filter && payload == "clear_counters")
		ids.push_back(bus::clearFaultCounts());
	else if (!filter && payload == "clear_history")
		ids.push_back(bus::clearFaultHistory());
	else
		return filter ? "the message has to be cleaned or replaced" : "the message has to be clear_counters or clear_history";
	return "";
}

std::string start(const std::string &command, const std::string &payload, std::vector<uint32_t> &ids) {
	std::string problem;
	if (command == "overrides")
		problem = startOverrides(payload, ids);
	else if (command == "settings")
		problem = startSetting(payload, ids);
	else if (command == "filter" || command == "faults")
		problem = startReset(command, payload, ids);
	else if (const auto node = command.starts_with("zone/") ? commands::findZone(command.substr(5)) : std::nullopt)
		problem = startZone(payload, *node, ids);
	else
		problem = "unknown zone";
	if (problem.empty() && std::ranges::find(ids, 0u) != ids.end())
		problem = "the add-on isn't reading the unit";
	return problem;
}

void takeCommands(const std::string &base) {
	while (true) {
		Message m;
		{
			const Lock lock;
			if (inbox.empty())
				return;
			m = std::move(inbox.front());
			inbox.pop_front();
		}
		constexpr std::string_view kSet = "/set";
		if (!m.topic.starts_with(base + "/") || !m.topic.ends_with(kSet)) // sent before the base topic changed
			continue;
		Pending p{m.topic.substr(base.size() + 1, m.topic.size() - base.size() - 1 - kSet.size()), std::move(m.payload), {}, {}};
		const std::string problem = m.problem ? m.problem : start(p.command, p.payload, p.ids);
		if (problem.empty())
			pending.push_back(std::move(p));
		else
			report(base, p.command, p.payload, key(hru::Outcome::Refused), problem);
	}
}

void reportResults(const std::string &base) {
	for (const hru::Result &r : bus::takeResults())
		for (Pending &p : pending)
			if (std::erase(p.ids, r.id) && r.outcome > p.result.outcome) // the worst one counts
				p.result = r;
	std::erase_if(pending, [&](const Pending &p) {
		if (!p.ids.empty())
			return false;
		report(base, p.command, p.payload, key(p.result.outcome), hru::text(p.result.reason));
		return true;
	});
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
		reportResults(s.base);
		const uint32_t changes = bus::takeChanges();
		bool any = now >= discoveryAt;
		for (Topic &t : topics) {
			t.due |= (changes & t.parts) != 0;
			any |= t.due && (!t.sentAt || now - t.sentAt >= t.interval);
		}
		// Without answers from the fan, the values are old.
		if (const char *wanted = bus::isAnswering() ? "online" : "offline"; availability != wanted && publish(s.base + "/availability", wanted))
			availability = wanted;
		if (!any)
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
	current.host = storage::text("mqtt_host").value_or("");
	current.port = static_cast<uint16_t>(storage::number("mqtt_port").value_or(current.port));
	current.username = storage::text("mqtt_user").value_or("");
	current.password = storage::text("mqtt_password").value_or("");
	current.base = storage::text("mqtt_base").value_or(current.base);
	current.discoveryPrefix = storage::text("mqtt_prefix").value_or(current.discoveryPrefix);
	// The client reports every attempt with several lines. status() says the same in one.
	for (const char *tag : {"mqtt_client", "transport_base", "esp-tls", "transport"})
		esp_log_level_set(tag, ESP_LOG_NONE);
	reload = true;
	xTaskCreatePinnedToCore(run, "publish", 6144, nullptr, 4, &task, 0);
}

const MqttSettings &settings() { return current; }

std::string store(const MqttSettings &s) {
	if (std::string problem = findProblem(s); !problem.empty())
		return problem;
	const bool stored = storage::setText("mqtt_host", s.host) && storage::setNumber("mqtt_port", s.port) && storage::setText("mqtt_user", s.username) &&
		storage::setText("mqtt_password", s.password) && storage::setText("mqtt_base", s.base) && storage::setText("mqtt_prefix", s.discoveryPrefix);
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
