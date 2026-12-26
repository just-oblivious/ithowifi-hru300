// SPDX-License-Identifier: GPL-3.0-or-later
// Answers DNS queries on the access point. Every name gets the add-on's address there, so that a phone that looks for the
// internet finds the page of the add-on.
#pragma once

#include <array>
#include <cstdint>
#include <span>
#include <vector>

constexpr size_t kMaxDnsQuery = 512; // the most that DNS allows in one UDP message

// The answer to a query, or empty if it isn't one that needs an answer. Questions for something else than an IPv4 address
// get an answer without a record, so that nobody waits for it.
std::vector<uint8_t> answerDns(std::span<const uint8_t> query, const std::array<uint8_t, 4> &address);
