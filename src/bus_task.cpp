// SPDX-License-Identifier: GPL-3.0-or-later
#include "bus_task.h"

#include <algorithm>
#include <atomic>
#include <cinttypes>
#include <deque>
#include <new>
#include <utility>

#include <client.h>
#include <esp_log.h>
#include <esp_system.h>
#include <esp_timer.h>
#include <freertos/FreeRTOS.h>
#include <freertos/semphr.h>
#include <freertos/task.h>
#include <jobs.h>

#include "hardware.h"
#include "memory.h"
#include "sender.h"
#include "sniffer.h"
#include "storage.h"

namespace bus {

namespace {

constexpr const char *kTag = "bus";
constexpr size_t kTraffic = 200;
constexpr size_t kFirstMessages = 40 * 1024; // about a minute
constexpr int64_t kSilence = 60 * 1000000;
constexpr hru::Time kFanStart = 15 * hru::kSecond; // the fan calls the display after 6 s
constexpr uint32_t kMaxDemandLimit = 24 * 60;       // minutes
constexpr int64_t kSaveInterval = 15 * 1000000;     // a demand has to stay the same for this long
constexpr int64_t kAfterPowerCut = 90 * 1000000;    // the sensors have then reported their first demand of 0
constexpr int64_t kAfterRestart = 10 * 1000000;
constexpr int kRestoreTries = 20;                   // of a stored demand, one each kSaveInterval
constexpr int64_t kLongHold = 50 * 1000;            // shorter ones are only counted
constexpr int64_t kStillHeld = 1000000;
constexpr int64_t kCutLog = 60 * 1000000;           // log it at most this often
constexpr UBaseType_t kPriority = 15; // above the web server, below the WiFi task

std::atomic<bool> control{false}; // overrides and settings
std::atomic<bool> injection{false};

// What the add-on has sent and not seen on the bus yet. Only for the bus task.
std::deque<hru::Frame> sent;
constexpr size_t kMaxSent = 4;

bool isReset(const hru::Frame &frame) {
	return frame.is(hru::cls::kFaultCounts, hru::Type::Change) || frame.is(hru::cls::kFaultHistory, hru::Type::Change) ||
		frame == hru::jobs::filterReset(hru::FilterAction::Cleaned) || frame == hru::jobs::filterReset(hru::FilterAction::Replaced);
}

bool isSetting(const hru::Frame &frame) {
	const hru::Bytes d = frame.data();
	const auto *info = frame.is(hru::cls::kSetting, hru::Type::Change) && d.size() == 19 ? hru::findSetting(d[17]) : nullptr;
	return info && info->writable;
}

// The library checks this too. This is a second lock that doesn't depend on it.
bool mayLeave(const hru::Frame &frame, bool knownUnit) {
	if (frame.messageClass() == hru::cls::kMenu) // even a query can change something here
		return knownUnit && isReset(frame);
	const auto rtu = hru::Rtu::parse(frame);
	const bool forZone = rtu && hru::node::isZone(rtu->node);
	if (frame.dest() == hru::kFan)
		return frame.type() == static_cast<uint8_t>(hru::Type::Query) ||
			(knownUnit && (isReset(frame) || (forZone && rtu->is(hru::Function::Report)))) ||
			(knownUnit && control && (frame.is(hru::cls::kOverride, hru::Type::Change) || isSetting(frame)));
	return rtu && (rtu->is(hru::Function::Read) || (knownUnit && forZone && rtu->is(hru::Function::Write)));
}

std::atomic<uint32_t> changes{0};

bool isUnitKnown(); // under the mutex

class Bus : public hru::Host {
public:
	bool send(const hru::Frame &frame) override {
		if (!mayLeave(frame, isUnitKnown())) {
			ESP_LOGE(kTag, "refused to send a change");
			return false;
		}
		const sender::Result result = sender::send(frame.bytes());
		if (result != sender::Result::Sent)
			ESP_LOGD(kTag, "class %04X: %s", static_cast<unsigned>(frame.messageClass()), sender::text(result));
		if (result != sender::Result::Sent)
			return false;
		sent.push_back(frame);
		if (sent.size() > kMaxSent)
			sent.pop_front();
		return true;
	}
	void onResult(const hru::Result &result) override {
		results.push_back(result);
	}
	std::vector<hru::Result> results; // under the mutex, like the client. Every command waits for its result, so none may get lost.
	void onChange(hru::Part part) override { changes |= 1u << static_cast<unsigned>(part); }
};

Bus host;
SemaphoreHandle_t mutex;
hru::Client *client = nullptr;
bool isUnitKnown() { return client && client->state().device && client->state().device->isSupported(); }
std::atomic<uint8_t> boardId{0};
std::atomic<bool> ready{false}, reading{true};
std::atomic<int64_t> statusAt{0}; // in microseconds, 0 for never
std::deque<Traffic> latest;
MessageBuffer *first = nullptr;
uint32_t total = 0, valid = 0, damaged = 0;

class Lock {
public:
	Lock() { xSemaphoreTake(mutex, portMAX_DELAY); }
	~Lock() { xSemaphoreGive(mutex); }
};

// The fan forgets its demands in a power cut, and so does the add-on. This keeps those of the add-on in the flash.
struct Demands {
	static constexpr uint32_t kNone = 0xFFFFFF;
	uint32_t saved = kNone, before = kNone; // a byte for each zone, 0xFF for none
	int64_t restoreAt = 0;
	bool restored = false;
	int tries = 0;
	bool touched[3] = {}; // by a command since the start
} demands;
uint32_t demandLimit = 0; // minutes

void keepDemands(void *) {
	if (!ready || !reading || !isAnswering())
		return;
	uint32_t now = 0;
	{
		const Lock lock;
		if (!client->state().house || client->state().inSetup())
			return;
		if (!demands.restored) {
			if (esp_timer_get_time() < demands.restoreAt)
				return;
			// Look again next time, because a message can fail. The stored demand is only replaced after that.
			demands.restored = ++demands.tries >= kRestoreTries;
			bool complete = true;
			for (int i = 0; i < 3; i++) {
				const auto node = static_cast<uint8_t>(hru::node::kHouse + i);
				const auto percent = static_cast<uint8_t>(demands.saved >> 8 * i);
				if (percent > 100 || demands.touched[i] || !client->state().hasZone(node) || client->bridgeDemand(node).value_or(0) ||
					client->ownDemand(node))
					continue;
				complete = false;
				ESP_LOGW(kTag, "sending the demand of %u %% for node %u again", percent, node);
				client->setDemand(node, percent);
			}
			demands.restored |= complete;
			return;
		}
		for (int i = 0; i < 3; i++)
			now |= uint32_t{client->ownDemand(static_cast<uint8_t>(hru::node::kHouse + i)).value_or(0xFF)} << 8 * i;
	}
	if (now != demands.saved && now == demands.before && storage::setNumber("demands", now))
		demands.saved = now;
	demands.before = now;
}

void take(const sniffer::Capture &capture) {
	const hru::Bytes bytes(capture.bytes, capture.size);
	const auto frame = capture.whole ? hru::Frame::parse(bytes) : std::nullopt;
	(frame ? valid : damaged)++;
	const auto time = static_cast<uint32_t>(capture.end / 1000);
	if (first)
		first->add(time, frame.has_value(), bytes);
	const auto mine = frame ? std::ranges::find(sent, *frame) : sent.end();
	const bool own = mine != sent.end();
	if (own)
		sent.erase(mine);
	latest.push_back({time, frame.has_value(), own, {bytes.begin(), bytes.end()}});
	total++;
	if (latest.size() > kTraffic)
		latest.pop_front();
	if (!frame)
		return;
	if (frame->source() == hru::kFan && frame->is(hru::cls::kStatus, hru::Type::Report))
		statusAt = capture.end;
	client->onFrame(*frame, static_cast<hru::Time>(capture.end));
}

// Logs when something other than a message has kept the bus busy.
void watchLines() {
	static uint32_t held = 0, cut = 0;
	static int64_t since = 0, cutLogged = -kCutLog;
	static bool reported = false;
	const sniffer::Counters in = sniffer::counters();
	const int64_t now = esp_timer_get_time();
	if (in.cut != cut && now - cutLogged > kCutLog) {
		cut = in.cut;
		cutLogged = now;
		ESP_LOGW(kTag, "the messages on the bus had no pause, %" PRIu32 " times since the start", cut);
	}
	if (!since && in.held != held) {
		since = now;
		reported = false;
	}
	held = in.held;
	if (!since)
		return;
	if (sniffer::isHeld()) {
		if (!reported && now - since > kStillHeld) {
			reported = true;
			ESP_LOGW(kTag, "something holds the data line of the bus low");
		}
		return;
	}
	if (now - since > kLongHold)
		ESP_LOGW(kTag, "the data line of the bus was held low for %" PRId64 " ms", (now - since) / 1000);
	since = 0;
}

void run(void *) {
	memory::neverWait();
	while (true) {
		const uint8_t id = hardware::detect();
		boardId = id;
		if (hardware::isSupported(id))
			break;
		ESP_LOGE(kTag, "unknown board 0x%02X, trying again in 10 s", id);
		vTaskDelay(pdMS_TO_TICKS(10000));
	}
	if (!sniffer::begin(hardware::kSnifferSda, hardware::kSnifferScl, xTaskGetCurrentTaskHandle())) {
		ESP_LOGE(kTag, "the sniffer doesn't start");
		vTaskDelete(nullptr);
	}
	sender::begin(hardware::kMasterSda, hardware::kMasterScl);
	ready = true;
	ESP_LOGW(kTag, "board found");

	while (true) {
		ulTaskNotifyTake(pdTRUE, 1);
		watchLines();
		const Lock lock;
		while (const sniffer::Capture *capture = sniffer::next()) {
			take(*capture);
			sniffer::release();
		}
		client->tick(static_cast<hru::Time>(esp_timer_get_time()));
	}
}

} // namespace

void begin() {
	mutex = xSemaphoreCreateMutex();
	client = new hru::Client(host);
	control = storage::number("control").value_or(0) == 1;
	client->allowOverridesAndSettings(control);
	demandLimit = std::min(storage::number("demand_limit").value_or(0), kMaxDemandLimit);
	client->setDemandLimit(demandLimit * hru::kMinute);
	demands.saved = storage::number("demands").value_or(Demands::kNone);
	demands.restored = demands.saved == Demands::kNone;
	const auto reason = esp_reset_reason();
	const bool powerCut = reason == ESP_RST_POWERON || reason == ESP_RST_BROWNOUT;
	demands.restoreAt = powerCut ? kAfterPowerCut : kAfterRestart;
	esp_timer_create_args_t args = {};
	args.callback = keepDemands;
	args.name = "demands";
	esp_timer_handle_t timer;
	if (esp_timer_create(&args, &timer) == ESP_OK)
		esp_timer_start_periodic(timer, kSaveInterval);
	if (powerCut)
		client->waitForFan(kFanStart);
	if (auto *memory = new (std::nothrow) uint8_t[kFirstMessages])
		first = new MessageBuffer(memory, kFirstMessages);
	xTaskCreatePinnedToCore(run, "bus", 8192, nullptr, kPriority, nullptr, 0);
}

void setReading(bool on) {
	if (!client)
		return;
	const Lock lock;
	client->pause(!on);
	reading = on;
	ESP_LOGW(kTag, "%s", on ? "sending queries" : "listening only");
}

bool isReading() { return reading; }

bool allowControl(bool allowed) {
	if (!client)
		return false;
	{
		const Lock lock;
		if (allowed && !isUnitKnown())
			return false;
		control = allowed;
		client->allowOverridesAndSettings(allowed);
	}
	storage::setNumber("control", allowed);
	ESP_LOGW(kTag, "overrides and settings are %s", allowed ? "allowed" : "off");
	return true;
}

bool isControlAllowed() { return control; }

namespace {

// Without queries, the client would keep a command until reading goes on, and then the user no longer expects it.
template <typename Action> uint32_t command(Action action) {
	if (!client || !ready || !reading)
		return 0;
	const Lock lock;
	return action();
}

} // namespace

uint32_t setOverrides(std::vector<hru::OverrideValue> values, uint32_t holdSeconds) {
	return command([&] { return client->setOverrides(std::move(values), holdSeconds); });
}

uint32_t releaseOverride(uint8_t item) {
	return command([&] { return client->releaseOverride(item); });
}

uint32_t releaseOverrides() {
	return command([] { return client->releaseOverrides(); });
}

uint32_t setMode(uint8_t node, hru::ModeCode mode, hru::Via via) {
	return command([&] { return client->setMode(node, mode, via); });
}

uint32_t setTimer(uint8_t node, uint8_t minutes, hru::Via via) {
	return command([&] { return client->setTimer(node, minutes, via); });
}

uint32_t setDemand(uint8_t node, std::optional<uint8_t> percent, hru::Via via) {
	return command([&] {
		if (client->state().hasZone(node)) // else the client refuses it
			demands.touched[node - hru::node::kHouse] = true;
		return client->setDemand(node, percent, via);
	});
}

uint32_t resetFilter(hru::FilterAction action) {
	return command([&] { return client->resetFilter(action); });
}

uint32_t clearFaultCounts() {
	return command([] { return client->clearFaultCounts(); });
}

uint32_t clearFaultHistory() {
	return command([] { return client->clearFaultHistory(); });
}

uint32_t writeSetting(uint8_t index, double value) {
	return command([&] { return client->writeSetting(index, value); });
}

uint32_t readSettings() {
	return command([] { return client->readSettings(); });
}

uint32_t readRegisters() {
	return command([] { return client->readRegisters(); });
}

void allowInjection(bool allowed) {
	injection = allowed;
	ESP_LOGW(kTag, "sending messages for debugging is %s", allowed ? "on" : "off");
}

std::string inject(std::vector<uint8_t> bytes, uint32_t &id) {
	if (!injection)
		return "sending messages is switched off";
	if (!client || !ready)
		return "the bus is not in use";
	bytes.push_back(hru::checksum(bytes));
	const auto frame = hru::Frame::parse(bytes);
	if (!frame)
		return "the length doesn't fit";
	const Lock lock;
	const hru::Refusal refusal = client->inject(*frame, id);
	if (refusal == hru::Refusal::None)
		ESP_LOGW(kTag, "debug message %02X%02X, type %u, for %02X", bytes[2], bytes[3], frame->type(), frame->dest());
	return hru::text(refusal);
}

bool setDemandLimit(uint32_t minutes) {
	if (!client || minutes > kMaxDemandLimit)
		return false;
	{
		const Lock lock;
		demandLimit = minutes;
		client->setDemandLimit(minutes * hru::kMinute);
	}
	return storage::setNumber("demand_limit", minutes);
}

std::vector<hru::Result> takeResults() {
	if (!client)
		return {};
	const Lock lock;
	return std::exchange(host.results, {});
}

uint32_t takeChanges() { return changes.exchange(0); }

bool isAnswering() {
	const int64_t at = statusAt;
	return at && esp_timer_get_time() - at < kSilence;
}

const MessageBuffer *firstMessages() { return first; }

std::unique_ptr<hru::State> state() {
	auto copy = std::make_unique<hru::State>();
	if (client) {
		const Lock lock;
		*copy = client->state();
	}
	return copy;
}

std::vector<hru::RegisterBlock> registers() {
	if (!client)
		return {};
	const Lock lock;
	return client->registers();
}

std::string diagnostics() {
	const sniffer::Counters in = ready ? sniffer::counters() : sniffer::Counters{};
	const sender::Counters out = sender::counters();
	char text[620];
	snprintf(text, sizeof text,
		"{\"board\":\"0x%02X\",\"ready\":%s,\"reading\":%s,\"control\":%s,\"injection\":%s,\"demand_limit\":%" PRIu32 ",\"valid\":%" PRIu32 ",\"damaged\":%" PRIu32 ",\"timeouts\":%" PRIu32
		",\"held\":%" PRIu32 ",\"cut\":%" PRIu32 ",\"overruns\":%" PRIu32 ",\"longest_us\":%" PRIu32 ",\"sent\":%" PRIu32 ",\"busy\":%" PRIu32 ",\"collisions\":%" PRIu32
		",\"no_answer\":%" PRIu32 ",\"send_timeouts\":%" PRIu32 "}",
		boardId.load(), ready ? "true" : "false", reading ? "true" : "false", control ? "true" : "false", injection ? "true" : "false", demandLimit, valid, damaged, in.timeouts, in.held, in.cut, in.overruns, in.longest,
		out.sent, out.busy, out.collisions, out.noAnswer, out.timeouts);
	return text;
}

std::vector<Traffic> traffic(uint32_t &number, size_t limit) {
	std::vector<Traffic> out;
	if (!client)
		return out;
	const Lock lock;
	const uint32_t oldest = total - static_cast<uint32_t>(latest.size());
	number = number > total ? oldest : std::max(number, oldest);
	for (; number < total && out.size() < limit; number++)
		out.push_back(latest[number - oldest]);
	return out;
}

} // namespace bus
