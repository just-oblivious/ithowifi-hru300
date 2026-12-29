// SPDX-License-Identifier: GPL-3.0-or-later
// What the client does, one class per kind of work.
#pragma once

#include "client.h"

namespace hru::jobs {

// Messages to the fan.
Frame query(uint16_t messageClass, Bytes data = {});
Frame settingQuery(uint8_t index);
Frame settingWrite(uint8_t index, uint32_t raw);
Frame overrideQuery(uint8_t item);
Frame overrideWrite(uint8_t item, uint32_t raw, bool on);
Frame filterReset(FilterAction action);

std::unique_ptr<Job> read(Frame query);
std::unique_ptr<Job> inject(Frame frame); // once, with an answer if there is one
std::unique_ptr<Job> readZone(uint8_t node);
std::unique_ptr<Job> readOverrides();
std::unique_ptr<Job> readValves();
std::unique_ptr<Job> readRemotes();

// Both read one part, and then leave the rest to a next job.
std::unique_ptr<Job> readSettings();
std::unique_ptr<Job> readAllRegisters(const State &state);

std::unique_ptr<Job> setMode(uint8_t node, ModeCode mode, uint8_t minutes, Via via);
// Sends a mode to the fan, unless the zone has another one by then.
std::unique_ptr<Job> forwardMode(uint8_t node, uint16_t word);
std::unique_ptr<Job> repeatBridgeMode(uint8_t node, uint16_t word, uint16_t before);
std::unique_ptr<Job> setDemand(uint8_t node, std::optional<uint8_t> percent, Via via);
// Gives the fan the demand that counts at that moment, after it has lost it.
std::unique_ptr<Job> restoreDemand(uint8_t node);
std::unique_ptr<Job> setOverrides(std::vector<OverrideValue> values, uint32_t holdSeconds);
std::unique_ptr<Job> releaseOverride(uint8_t item);
std::unique_ptr<Job> releaseOverrides();
std::unique_ptr<Job> writeSetting(uint8_t index, double value);
std::unique_ptr<Job> resetFilter(FilterAction action);
std::unique_ptr<Job> clearFaultCounts();
std::unique_ptr<Job> clearFaultHistory();

} // namespace hru::jobs
