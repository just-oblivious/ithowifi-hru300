// SPDX-License-Identifier: GPL-3.0-or-later
// Connects the protocol library to the I2C bus.
//
// The only changes that can leave the add-on are modes, demands, overrides, settings, and resets of the filter and the faults, and only to a
// unit that this firmware knows. Overrides and settings also need the permission of the user.
#pragma once

#include <cstdint>
#include <memory>
#include <string>
#include <vector>

#include <client.h>
#include <message_buffer.h>
#include <state.h>

namespace bus {

struct Traffic {
	uint32_t milliseconds;
	bool valid; // the length and the checksum are right
	bool own;   // from the add-on, which uses the address of the display
	std::vector<uint8_t> bytes;
};

// Looks for the board and keeps looking until it finds it.
void begin();

// Pauses the add-on's own queries, or goes on with them. The add-on always starts with queries.
void setReading(bool reading);
bool isReading();

// Whether overrides and changes of settings are allowed. Off until the user has allowed them on the page. The choice
// survives a restart. False when the unit isn't one that this firmware knows.
bool allowControl(bool allowed);
bool isControlAllowed();

// Commands. Each returns the id of its result, or 0 when the bus is not in use, and then no result comes.
uint32_t setOverrides(std::vector<hru::OverrideValue> values, uint32_t holdSeconds);
uint32_t releaseOverride(uint8_t item);
uint32_t releaseOverrides();
uint32_t setMode(uint8_t node, hru::ModeCode mode, hru::Via via);
uint32_t setTimer(uint8_t node, uint8_t minutes, hru::Via via);
uint32_t setDemand(uint8_t node, std::optional<uint8_t> percent, hru::Via via);
uint32_t resetFilter(hru::FilterAction action);
uint32_t clearFaultCounts();
uint32_t clearFaultHistory();
uint32_t writeSetting(uint8_t index, double value);
uint32_t readSettings();
uint32_t readRegisters(); // for registers()
// Sends a message for debugging, given without its checksum, also while reading is paused. It passes the same checks as every
// other message. Returns why it is refused, or empty, and then the id is for the result.
std::string inject(std::vector<uint8_t> bytes, uint32_t &id);
// Whether inject() works. Off after every restart.
void allowInjection(bool allowed);
std::vector<hru::Result> takeResults();

// Ends a demand that hasn't been sent again for this many minutes. 0 switches it off. False when it is too long.
bool setDemandLimit(uint32_t minutes);

// What has changed since the last call, one bit for each hru::Part.
uint32_t takeChanges();
// False when the fan hasn't reported its status for a minute.
bool isAnswering();

// A copy. It is about 5 kB, too much for a stack.
std::unique_ptr<hru::State> state();
std::string diagnostics(); // JSON
// What the last readRegisters() has found.
std::vector<hru::RegisterBlock> registers();

// The messages since the start, until the memory for them is full. Null if there is no memory.
const MessageBuffer *firstMessages();

// At most `limit` of the latest messages after a number. It moves that number past them.
std::vector<Traffic> traffic(uint32_t &number, size_t limit);

} // namespace bus
