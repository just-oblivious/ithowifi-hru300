// SPDX-License-Identifier: GPL-3.0-or-later
// Connects the protocol library to the I2C bus.
//
// This version only reads. It listens until the user asks for queries, and it remembers that choice. Nothing that changes
// the unit can leave the add-on.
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

// Starts or stops the add-on's own queries.
void setReading(bool reading);
// Does the same after the next start.
void rememberReading();
bool isReading();

// A copy. It is about 5 kB, too much for a stack.
std::unique_ptr<hru::State> state();
std::string diagnostics(); // JSON

// The messages since the start, until the memory for them is full. Null if there is no memory.
const MessageBuffer *firstMessages();

// The latest messages after a number. It moves that number to the end.
std::vector<Traffic> traffic(uint32_t &number);

} // namespace bus
