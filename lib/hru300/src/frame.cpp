// SPDX-License-Identifier: GPL-3.0-or-later
#include "frame.h"

#include <algorithm>

namespace hru {

uint8_t checksum(Bytes bytes) {
	uint8_t sum = 0;
	for (uint8_t b : bytes)
		sum = static_cast<uint8_t>(sum + b);
	return static_cast<uint8_t>(-sum);
}

std::optional<Frame> Frame::build(uint8_t dest, uint16_t messageClass, Type type, Bytes data) {
	if (data.size() > kMaxData)
		return std::nullopt;
	Frame f;
	f.bytes_[0] = dest;
	f.bytes_[1] = kDisplay;
	f.bytes_[2] = static_cast<uint8_t>(messageClass >> 8 | 0x80);
	f.bytes_[3] = static_cast<uint8_t>(messageClass);
	f.bytes_[4] = static_cast<uint8_t>(type);
	f.bytes_[5] = static_cast<uint8_t>(data.size());
	std::copy(data.begin(), data.end(), f.bytes_.begin() + kHeader);
	const size_t end = kHeader + data.size();
	f.bytes_[end] = checksum(Bytes(f.bytes_.data(), end));
	f.size_ = end + 1;
	return f;
}

std::optional<Frame> Frame::parse(Bytes raw) {
	if (raw.size() < kHeader + 1 || raw.size() > kMaxSize || raw.size() != kHeader + raw[5] + 1u || checksum(raw) != 0)
		return std::nullopt;
	Frame f;
	std::copy(raw.begin(), raw.end(), f.bytes_.begin());
	f.size_ = raw.size();
	return f;
}

bool Frame::operator==(const Frame &other) const {
	return std::ranges::equal(bytes(), other.bytes());
}

} // namespace hru
