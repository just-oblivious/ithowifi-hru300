// SPDX-License-Identifier: GPL-3.0-or-later
#include "control.h"

#include <algorithm>
#include <charconv>
#include <list>
#include <memory>

#include <client.h>
#include <commands.h>
#include <esp_log.h>
#include <freertos/FreeRTOS.h>
#include <freertos/semphr.h>

#include "bus_task.h"
#include "parse_json.h"

namespace control {

namespace {

constexpr const char *kTag = "control";
constexpr ptrdiff_t kMaxFromPage = 32; // the add-on runs out of memory at some hundreds

// One command of a user can need several commands to the unit.
struct Pending {
	Origin origin;
	Report report;
	std::vector<uint32_t> ids;
	hru::Result result;
};
std::list<Pending> pending; // under the mutex. A list, so that takeReports() needs no memory while it has the mutex.
SemaphoreHandle_t mutex;

class Lock {
public:
	Lock() { xSemaphoreTake(mutex, portMAX_DELAY); }
	~Lock() { xSemaphoreGive(mutex); }
};

// False when the message isn't a JSON object.
bool readFields(const std::string &payload, std::vector<commands::Field> &out) {
	const Json json = parseJson(payload);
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
std::string startZone(Origin origin, const std::string &payload, uint8_t node, std::vector<uint32_t> &ids) {
	std::vector<commands::Field> fields;
	if (!readFields(payload, fields))
		return "the message isn't a JSON object";
	commands::Zone wanted;
	if (std::string problem = commands::parse(fields, node, wanted); !problem.empty())
		return problem;
	const hru::Via via = origin == Origin::Mqtt ? hru::Via::Mqtt : hru::Via::Web;
	if (wanted.timer)
		ids.push_back(bus::setTimer(node, *wanted.timer, via));
	if (wanted.mode)
		ids.push_back(bus::setMode(node, *wanted.mode, via));
	if (wanted.changesDemand)
		ids.push_back(bus::setDemand(node, wanted.demand, via));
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

// MQTT has only the desired temperature. The other settings are for the page.
std::string startSetting(Origin origin, const std::string &payload, std::vector<uint32_t> &ids) {
	std::vector<commands::Field> fields;
	if (!readFields(payload, fields))
		return "the message isn't a JSON object";
	const auto state = bus::state();
	commands::SettingWrite wanted;
	if (std::string problem = commands::parse(fields, state->settings, wanted); !problem.empty())
		return problem;
	if (origin == Origin::Mqtt && wanted.index != hru::kDesiredTemperature)
		return "this setting can only be changed on the page of the add-on";
	ids.push_back(bus::writeSetting(wanted.index, wanted.value));
	return "";
}

// For debugging, on the page only: a message in hexadecimal, without its checksum.
std::string startInjection(const std::string &payload, std::vector<uint32_t> &ids) {
	std::vector<uint8_t> bytes;
	for (size_t i = 0; i < payload.size(); i += 2) {
		uint8_t b = 0;
		const char *end = payload.data() + std::min(i + 2, payload.size());
		if (std::from_chars(payload.data() + i, end, b, 16).ptr != payload.data() + i + 2)
			return "the message isn't hexadecimal";
		bytes.push_back(b);
	}
	uint32_t id = 0;
	std::string problem = bus::inject(std::move(bytes), id);
	if (problem.empty())
		ids.push_back(id);
	return problem;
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

std::string start(Origin origin, const std::string &command, const std::string &payload, std::vector<uint32_t> &ids) {
	std::string problem;
	if (command == "overrides")
		problem = startOverrides(payload, ids);
	else if (command == "settings")
		problem = startSetting(origin, payload, ids);
	else if (command == "inject" && origin == Origin::Page)
		problem = startInjection(payload, ids);
	else if (command == "settings/read" && origin == Origin::Page)
		ids.push_back(bus::readSettings());
	else if (command == "registers/read" && origin == Origin::Page)
		ids.push_back(bus::readRegisters());
	else if (command == "filter" || command == "faults")
		problem = startReset(command, payload, ids);
	else if (const auto node = command.starts_with("zone/") ? commands::findZone(command.substr(5)) : std::nullopt)
		problem = startZone(origin, payload, *node, ids);
	else
		problem = "unknown zone";
	if (problem.empty() && std::ranges::find(ids, 0u) != ids.end())
		problem = "the add-on isn't reading the unit";
	return problem;
}

void finish(Pending &p, hru::Outcome outcome, const std::string &reason) {
	p.report.outcome = key(outcome);
	p.report.reason = reason;
	// Something may send the same command every minute, so only a problem is worth a line in the log. The line is cut off, because
	// the serial port takes 90 ms for 1,000 characters, and the task waits for it.
	if (!reason.empty())
		ESP_LOGW(kTag, "%.40s %.200s: %s, %s", p.report.command.c_str(), p.report.payload.c_str(), p.report.outcome, reason.c_str());
}

} // namespace

void begin() { mutex = xSemaphoreCreateMutex(); }

bool submit(Origin origin, uint32_t id, std::string command, std::string payload) {
	const Lock lock; // until the command is in the list, or its result could come too early
	// Refused commands count too, because they stay in the list until takeReports(). MQTT has its own limit.
	if (origin == Origin::Page && std::ranges::count(pending, origin, &Pending::origin) >= kMaxFromPage)
		return false;
	Pending p{origin, {std::move(command), std::move(payload), nullptr, {}, id}, {}, {}};
	if (const std::string problem = start(origin, p.report.command, p.report.payload, p.ids); !problem.empty()) {
		p.ids.clear();
		finish(p, hru::Outcome::Refused, problem);
		if (origin == Origin::Page) // a page only needs the id, and the text of many commands takes a lot of memory
			p.report.command = p.report.payload = std::string();
	}
	pending.push_back(std::move(p));
	return true;
}

std::vector<Report> takeReports(Origin origin) {
	std::list<Pending> finished;
	{
		const Lock lock;
		for (const hru::Result &r : bus::takeResults())
			for (Pending &p : pending)
				if (std::erase(p.ids, r.id)) {
					if (r.outcome > p.result.outcome) // the worst one counts
						p.result = r;
					if (p.ids.empty())
						finish(p, p.result.outcome, hru::text(p.result.reason));
				}
		for (auto it = pending.begin(); it != pending.end();) {
			const auto p = it++;
			if (p->origin == origin && p->report.outcome)
				finished.splice(finished.end(), pending, p);
		}
	}
	// Without the mutex. A task that waits for memory would otherwise keep the web server from working, and so from freeing any.
	std::vector<Report> out;
	out.reserve(finished.size());
	for (Pending &p : finished)
		out.push_back(std::move(p.report));
	return out;
}

} // namespace control
