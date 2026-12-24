// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <frame.h>
#include <string>
#include <vector>

inline std::vector<uint8_t> hex(const std::string &text) {
	std::vector<uint8_t> out;
	for (size_t at = 0; at < text.size(); at += 3)
		out.push_back(static_cast<uint8_t>(std::stoi(text.substr(at, 2), nullptr, 16)));
	return out;
}

inline std::string hex(hru::Bytes bytes) {
	static constexpr char digits[] = "0123456789ABCDEF";
	std::string out;
	for (uint8_t b : bytes) {
		if (!out.empty())
			out += ' ';
		out += digits[b >> 4];
		out += digits[b & 15];
	}
	return out;
}

inline std::string hex(const hru::Frame &frame) { return hex(frame.bytes()); }
