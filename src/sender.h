// SPDX-License-Identifier: GPL-3.0-or-later
// Sends messages on the I2C bus as one of several masters.
//
// ESP-IDF's driver isn't used. When it finds the bus busy, it sends clock pulses to free it, and those would damage a
// message between the fan and the display.
#pragma once

#include <cstdint>
#include <span>

#include <soc/gpio_num.h>

namespace sender {

enum class Result : uint8_t {
	Sent,
	Busy,      // nothing was sent
	Collision, // another master sent at the same time and won
	NoAnswer,  // nobody acknowledged a byte
	Timeout,
};

struct Counters {
	uint32_t sent, busy, collisions, noAnswer, timeouts;
};

void begin(gpio_num_t sda, gpio_num_t scl);
// The first byte is the address. At most 128 bytes. It waits until the message is out, about 0.1 ms per byte.
Result send(std::span<const uint8_t> message);
Counters counters();
const char *text(Result result);

} // namespace sender
