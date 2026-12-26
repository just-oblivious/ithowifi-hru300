// SPDX-License-Identifier: GPL-3.0-or-later
// Reads every message on the I2C bus, whoever sends it.
//
// A start condition raises an interrupt on core 1, and the interrupt handler then follows the two lines until the stop
// condition. That takes up to about 10 ms per message. The network runs on core 0, so it doesn't notice.
#pragma once

#include <cstddef>
#include <cstdint>
#include <span>

#include <freertos/FreeRTOS.h>
#include <freertos/task.h>
#include <soc/gpio_num.h>

namespace sniffer {

struct Capture {
	static constexpr size_t kCapacity = 140;
	int64_t end;       // in microseconds since the start
	uint16_t duration; // in microseconds
	uint8_t size;
	uint8_t nacks;
	bool whole;
	uint8_t bytes[kCapacity];
};

struct Counters {
	uint32_t messages; // that ended with a stop or a start condition
	uint32_t timeouts; // the clock stood still in the middle of a message
	uint32_t overruns; // nobody read the captures in time
	uint32_t longest;  // microseconds for one message
	uint32_t held;     // timeouts with the data line low and the clock high
	uint32_t cut;      // messages followed each other without a pause for too long
};

// Notifies the task after each message.
bool begin(gpio_num_t sda, gpio_num_t scl, TaskHandle_t task);
// The next message, or null. It stays valid until release().
const Capture *next();
void release();

Counters counters();
// True while a message is under way.
bool isBusy();
// The data line is low and the clock is high. During a message that lasts only microseconds.
bool isHeld();

#ifdef HRU_QEMU
// Adds a message as if it came from the bus. False when nobody has read the earlier ones yet.
bool feed(std::span<const uint8_t> bytes);
#endif

} // namespace sniffer
