// SPDX-License-Identifier: GPL-3.0-or-later
// The state of the unit as JSON, with the keys that every interface uses.
#pragma once

#include <optional>
#include <string>

#include "state.h"

namespace hru::json {

std::string device(const State &state);
std::string status(const State &state);
std::string registers(const RegisterBlock &block);
std::string zone(const State &state, uint8_t node);
std::string overrides(const State &state);
std::string remotes(const State &state);
std::string rfId(const Remote &remote); // such as 12:34:56
const char *remoteType(const Remote &remote); // or null
std::string settings(const State &state, std::optional<uint8_t> only = {}); // all of them, or the one with this index

// null for an infinite value or one that isn't a number, because JSON has neither.
std::string number(double value);

// Text with quotes, escaped. What isn't valid UTF-8 becomes U+FFFD, because a browser closes a websocket that gets it.
std::string quoted(std::string_view text);

} // namespace hru::json
