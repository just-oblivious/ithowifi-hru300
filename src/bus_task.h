// SPDX-License-Identifier: GPL-3.0-or-later
// Connects the protocol library to the I2C bus.
//
// This version only reads. Nothing that changes the unit can leave the add-on.
#pragma once

#include <cstdint>
#include <memory>
#include <string>
#include <vector>

#include <message_buffer.h>
#include <state.h>

namespace bus {

struct Traffic {
	uint32_t milliseconds;
	bool valid; // the length and the checksum are right
	std::vector<uint8_t> bytes;
};

// Looks for the board and keeps looking until it finds it.
void begin();

// Pauses the add-on's own queries, or goes on with them. The add-on always starts with queries.
void setReading(bool reading);
bool isReading();

// What has changed since the last call, one bit for each hru::Part.
uint32_t takeChanges();
// False when the fan hasn't reported its status for a minute.
bool isAnswering();

// A copy. It is about 5 kB, too much for a stack.
std::unique_ptr<hru::State> state();
std::string diagnostics(); // JSON

// The messages since the start, until the memory for them is full. Null if there is no memory.
const MessageBuffer *firstMessages();

// The latest messages after a number. It moves that number to the end.
std::vector<Traffic> traffic(uint32_t &number);

} // namespace bus
