// SPDX-License-Identifier: GPL-3.0-or-later
#include "bus_task.h"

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

#include "hardware.h"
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
constexpr UBaseType_t kPriority = 15; // above the web server, below the WiFi task

std::atomic<bool> control{false};

// The library refuses changes until allowWrites(). This is a second lock that doesn't depend on it.
bool mayLeave(const hru::Frame &frame) {
	if (frame.dest() == hru::kFan)
		return frame.type() == static_cast<uint8_t>(hru::Type::Query) || (control && frame.is(hru::cls::kOverride, hru::Type::Change));
	const auto rtu = hru::Rtu::parse(frame);
	return rtu && rtu->is(hru::Function::Read);
}

std::atomic<uint32_t> changes{0};

class Bus : public hru::Host {
public:
	bool send(const hru::Frame &frame) override {
		if (!mayLeave(frame)) {
			ESP_LOGE(kTag, "refused to send a change");
			return false;
		}
		const sender::Result result = sender::send(frame.bytes());
		if (result != sender::Result::Sent)
			ESP_LOGD(kTag, "class %04X: %s", static_cast<unsigned>(frame.messageClass()), sender::text(result));
		return result == sender::Result::Sent;
	}
	void onResult(const hru::Result &result) override { results.push_back(result); }
	std::vector<hru::Result> results; // under the mutex, like the client
	void onChange(hru::Part part) override { changes |= 1u << static_cast<unsigned>(part); }
};

Bus host;
SemaphoreHandle_t mutex;
hru::Client *client = nullptr;
std::atomic<uint8_t> boardId{0};
std::atomic<bool> ready{false}, reading{true};
std::atomic<uint32_t> statusAt{0}; // in milliseconds, 0 for never
std::deque<Traffic> latest;
MessageBuffer *first = nullptr;
uint32_t total = 0, valid = 0, damaged = 0;

class Lock {
public:
	Lock() { xSemaphoreTake(mutex, portMAX_DELAY); }
	~Lock() { xSemaphoreGive(mutex); }
};

void take(const sniffer::Capture &capture) {
	const hru::Bytes bytes(capture.bytes, capture.size);
	const auto frame = capture.whole ? hru::Frame::parse(bytes) : std::nullopt;
	(frame ? valid : damaged)++;
	const auto time = static_cast<uint32_t>(capture.end / 1000);
	if (first)
		first->add(time, frame.has_value(), bytes);
	latest.push_back({time, frame.has_value(), {bytes.begin(), bytes.end()}});
	total++;
	if (latest.size() > kTraffic)
		latest.pop_front();
	if (!frame)
		return;
	if (frame->source() == hru::kFan && frame->is(hru::cls::kStatus, hru::Type::Report))
		statusAt = time;
	client->onFrame(*frame, static_cast<hru::Time>(capture.end));
}

void run(void *) {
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
	client->allowZoneRepairs(false);
	control = storage::number("control").value_or(0) == 1;
	client->allowWrites(control);
	if (const auto reason = esp_reset_reason(); reason == ESP_RST_POWERON || reason == ESP_RST_BROWNOUT)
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
		if (allowed && !(client->state().device && client->state().device->isSupported()))
			return false;
		control = allowed;
		client->allowWrites(allowed);
	}
	storage::setNumber("control", allowed);
	ESP_LOGW(kTag, "changes to the unit are %s", allowed ? "allowed" : "off");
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

std::vector<hru::Result> takeResults() {
	if (!client)
		return {};
	const Lock lock;
	return std::exchange(host.results, {});
}

uint32_t takeChanges() { return changes.exchange(0); }

bool isAnswering() {
	const uint32_t at = statusAt;
	return at && esp_timer_get_time() - int64_t{at} * 1000 < kSilence;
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

std::string diagnostics() {
	const sniffer::Counters in = ready ? sniffer::counters() : sniffer::Counters{};
	const sender::Counters out = sender::counters();
	char text[480];
	snprintf(text, sizeof text,
		"{\"board\":\"0x%02X\",\"ready\":%s,\"reading\":%s,\"control\":%s,\"valid\":%" PRIu32 ",\"damaged\":%" PRIu32 ",\"timeouts\":%" PRIu32
		",\"overruns\":%" PRIu32 ",\"longest_us\":%" PRIu32 ",\"sent\":%" PRIu32 ",\"busy\":%" PRIu32 ",\"collisions\":%" PRIu32
		",\"no_answer\":%" PRIu32 ",\"send_timeouts\":%" PRIu32 "}",
		boardId.load(), ready ? "true" : "false", reading ? "true" : "false", control ? "true" : "false", valid, damaged, in.timeouts, in.overruns, in.longest,
		out.sent, out.busy, out.collisions, out.noAnswer, out.timeouts);
	return text;
}

std::vector<Traffic> traffic(uint32_t &number) {
	std::vector<Traffic> out;
	if (!client)
		return out;
	const Lock lock;
	const uint32_t oldest = total - static_cast<uint32_t>(latest.size());
	for (uint32_t n = number > total ? oldest : std::max(number, oldest); n < total; n++)
		out.push_back(latest[n - oldest]);
	number = total;
	return out;
}

} // namespace bus
