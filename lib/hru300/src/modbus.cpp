// SPDX-License-Identifier: GPL-3.0-or-later
#include "modbus.h"

#include <algorithm>

namespace hru {

namespace {

constexpr uint8_t kRtu = 0x02; // the sub-command for Modbus

struct Writer {
	std::array<uint8_t, 64> bytes{};
	size_t size = 0;

	Writer &byte(uint8_t b) {
		bytes[size++] = b;
		return *this;
	}
	Writer &word(uint16_t w) { return byte(static_cast<uint8_t>(w >> 8)).byte(static_cast<uint8_t>(w)); }

	Frame to(uint8_t dest) {
		const uint16_t crc = crc16(Bytes(bytes.data() + 1, size - 1));
		byte(static_cast<uint8_t>(crc)).byte(static_cast<uint8_t>(crc >> 8));
		return *Frame::build(dest, cls::kTunnel, Type::Report, Bytes(bytes.data(), size));
	}
};

} // namespace

uint16_t crc16(Bytes bytes) {
	uint16_t crc = 0xFFFF;
	for (uint8_t b : bytes) {
		crc ^= b;
		for (int bit = 0; bit < 8; bit++)
			crc = static_cast<uint16_t>(crc & 1 ? crc >> 1 ^ 0xA001 : crc >> 1);
	}
	return crc;
}

std::optional<Rtu> Rtu::parse(const Frame &frame) {
	const Bytes d = frame.data();
	if (!frame.is(cls::kTunnel, Type::Report) || d.size() < 5 || d[0] != kRtu)
		return std::nullopt;
	const Bytes rtu = d.subspan(1);
	const size_t end = rtu.size() - 2;
	if (crc16(rtu.first(end)) != (rtu[end] | rtu[end + 1] << 8))
		return std::nullopt;
	return Rtu{rtu[0], rtu[1], rtu.subspan(2, end - 2)};
}

Frame readRegisters(uint8_t node, uint16_t first, uint16_t count) {
	return Writer().byte(kRtu).byte(node).byte(0x03).word(first).word(count).to(kDisplay);
}

Frame writeRegister(uint8_t node, uint16_t number, uint16_t value) {
	return Writer().byte(kRtu).byte(node).byte(0x10).word(number).word(1).byte(2).word(value).to(kDisplay);
}

Frame reportRegisters(uint8_t node, std::span<const Register> registers) {
	const auto some = registers.first(std::min<size_t>(registers.size(), 8));
	Writer w;
	w.byte(kRtu).byte(node).byte(0x66).byte(static_cast<uint8_t>(some.size()));
	for (const Register &r : some)
		w.word(r.number).word(r.value);
	return w.to(kFan);
}

} // namespace hru
