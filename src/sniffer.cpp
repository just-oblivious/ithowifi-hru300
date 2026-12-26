// SPDX-License-Identifier: GPL-3.0-or-later
#include "sniffer.h"

#include <algorithm>
#include <atomic>

#include <driver/gpio.h>
#include <esp_cpu.h>
#include <esp_timer.h>
#include <i2c_decoder.h>
#include <soc/gpio_struct.h>

namespace sniffer {

namespace {

constexpr uint32_t kCyclesPerUs = CONFIG_ESP_DEFAULT_CPU_FREQ_MHZ;
constexpr uint32_t kClockTimeout = 2000 * kCyclesPerUs; // a slave may hold the clock for a while
constexpr uint32_t kLimit = 30000 * kCyclesPerUs;       // for one message
constexpr uint32_t kTotalLimit = 100000 * kCyclesPerUs; // for one interrupt. With kLimit, far below the interrupt watchdog's 300 ms.
constexpr uint32_t kSlots = 16;
constexpr int kCore = 1;
constexpr UBaseType_t kReadyIndex = 1; // index 0 announces messages

DRAM_ATTR Capture slots[kSlots];
DRAM_ATTR std::atomic<uint32_t> written{0}, taken{0};
DRAM_ATTR volatile Counters count;
DRAM_ATTR volatile bool busy = false;
DRAM_ATTR uint32_t sdaMask, sclMask;
DRAM_ATTR TaskHandle_t reader;
DRAM_ATTR uint8_t spare[Capture::kCapacity];

// Follows one message and returns what ended it. None: nothing did, but it took too long.
I2cDecoder::Event IRAM_ATTR capture() {
	const uint32_t slot = written.load(std::memory_order_relaxed);
	const bool isFree = slot - taken.load(std::memory_order_acquire) < kSlots;
	Capture &c = slots[slot % kSlots];

	I2cDecoder decoder;
	decoder.begin(isFree ? c.bytes : spare, Capture::kCapacity);
	const uint32_t began = esp_cpu_get_cycle_count();
	uint32_t lastEdge = began;
	I2cDecoder::Event event;
	do {
		const uint32_t pins = GPIO.in;
		event = decoder.sample(pins & sdaMask, pins & sclMask);
		const uint32_t now = esp_cpu_get_cycle_count();
		if (event == I2cDecoder::Event::Edge)
			lastEdge = now;
		else if (now - lastEdge > kClockTimeout || now - began > kLimit) {
			if (!(pins & sdaMask) && (pins & sclMask))
				count.held = count.held + 1;
			break;
		}
	} while (event == I2cDecoder::Event::None || event == I2cDecoder::Event::Edge);

	const uint32_t duration = (esp_cpu_get_cycle_count() - began) / kCyclesPerUs;
	if (duration > count.longest)
		count.longest = duration;
	const bool ended = event == I2cDecoder::Event::Stop || event == I2cDecoder::Event::Start;
	if (ended)
		count.messages = count.messages + 1;
	else
		count.timeouts = count.timeouts + 1;
	if (!isFree) {
		count.overruns = count.overruns + 1;
	} else if (decoder.size() > 0) {
		c.end = esp_timer_get_time();
		c.duration = static_cast<uint16_t>(duration);
		c.size = static_cast<uint8_t>(decoder.size() < Capture::kCapacity ? decoder.size() : Capture::kCapacity);
		c.nacks = decoder.nacks();
		c.whole = ended && decoder.isWhole();
		written.store(slot + 1, std::memory_order_release);
	}
	return event;
}

void IRAM_ATTR onEdge(void *) {
	const uint32_t began = esp_cpu_get_cycle_count();
	auto event = I2cDecoder::Event::Stop;
	// Something can hold the data line low while the clock is high, which looks like a start condition for as long as it
	// lasts. Then wait for the next edge instead of trying again. Staying here would trigger the interrupt watchdog.
	while (event == I2cDecoder::Event::Stop) {
		// The data line has raised this interrupt many times during a message. Clear that before looking at the lines, so
		// that the next start condition isn't missed.
		GPIO.status_w1tc = GPIO.status;
		const uint32_t pins = GPIO.in;
		if ((pins & sdaMask) || !(pins & sclMask))
			break;
		busy = true;
		do {
			event = capture();
			if (esp_cpu_get_cycle_count() - began > kTotalLimit) {
				count.cut = count.cut + 1;
				event = I2cDecoder::Event::None;
				// Forget the start condition that has just come. It would raise this interrupt again at once, before the
				// tick of this core gets its turn.
				GPIO.status_w1tc = GPIO.status;
			}
		} while (event == I2cDecoder::Event::Start);
		busy = false;
	}
	BaseType_t woken = pdFALSE;
	if (written.load(std::memory_order_relaxed) != taken.load(std::memory_order_relaxed))
		vTaskNotifyGiveFromISR(reader, &woken);
	if (woken)
		portYIELD_FROM_ISR();
}

} // namespace

bool begin(gpio_num_t sda, gpio_num_t scl, TaskHandle_t task) {
	configASSERT(sda < 32 && scl < 32); // one register holds both
	sdaMask = 1u << sda;
	sclMask = 1u << scl;
	reader = task;
	gpio_config_t config = {};
	config.pin_bit_mask = 1ULL << sda | 1ULL << scl;
	config.mode = GPIO_MODE_INPUT;
	if (gpio_config(&config) != ESP_OK)
		return false;
	static gpio_num_t pin;
	static esp_err_t result;
	static TaskHandle_t caller;
	pin = sda;
	result = ESP_FAIL;
	caller = xTaskGetCurrentTaskHandle();
	// An interrupt belongs to the core that registers it. Don't use esp_ipc_call_blocking() for this: gpio_isr_register()
	// calls it as well, and the two wait for each other forever.
	const auto enable = [](void *) {
		result = gpio_isr_register(onEdge, nullptr, ESP_INTR_FLAG_IRAM | ESP_INTR_FLAG_LEVEL3, nullptr);
		if (result == ESP_OK)
			result = gpio_set_intr_type(pin, GPIO_INTR_NEGEDGE);
		if (result == ESP_OK)
			result = gpio_intr_enable(pin);
		xTaskNotifyGiveIndexed(caller, kReadyIndex);
		vTaskDelete(nullptr);
	};
	if (xTaskCreatePinnedToCore(enable, "sniffer", 4096, nullptr, uxTaskPriorityGet(nullptr), nullptr, kCore) != pdPASS)
		return false;
	ulTaskNotifyTakeIndexed(kReadyIndex, pdTRUE, portMAX_DELAY);
	return result == ESP_OK;
}

const Capture *next() {
	const uint32_t slot = taken.load(std::memory_order_relaxed);
	return slot == written.load(std::memory_order_acquire) ? nullptr : &slots[slot % kSlots];
}

void release() { taken.fetch_add(1, std::memory_order_release); }

Counters counters() { return {count.messages, count.timeouts, count.overruns, count.longest, count.held, count.cut}; }

bool isBusy() { return busy; }

bool isHeld() {
	const uint32_t pins = GPIO.in;
	return !(pins & sdaMask) && (pins & sclMask);
}

#ifdef HRU_QEMU
bool feed(std::span<const uint8_t> bytes) {
	const uint32_t slot = written.load();
	if (slot - taken.load() >= kSlots)
		return false;
	Capture &c = slots[slot % kSlots];
	c.end = esp_timer_get_time();
	c.size = static_cast<uint8_t>(std::min(bytes.size(), Capture::kCapacity));
	c.whole = true;
	std::copy_n(bytes.begin(), c.size, c.bytes);
	written.store(slot + 1);
	return true;
}
#endif

} // namespace sniffer
