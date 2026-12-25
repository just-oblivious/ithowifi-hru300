// SPDX-License-Identifier: GPL-3.0-or-later
// Modbus RTU frames inside message class 0x4F3A. The fan is the master. Its nodes are behind the RF bridge, and the
// display passes the frames on in both directions.
#pragma once

#include "frame.h"

namespace hru {

namespace node {
inline constexpr uint8_t kBridge = 1;
inline constexpr uint8_t kHouse = 2;
inline constexpr uint8_t kLiving = 3;
inline constexpr uint8_t kSleeping = 4;
inline constexpr bool isZone(uint8_t n) { return n >= kHouse && n <= kSleeping; }
} // namespace node

namespace reg {
inline constexpr uint16_t kIdentity = 0x9C40;
inline constexpr uint16_t kDeviceType = 0x9C55; // two registers, the low word first
inline constexpr uint16_t kLastHeard = 0x9CA4; // counts from the start of the bridge for a device that it hasn't heard yet
inline constexpr uint16_t kSignal = 0x9CAD;
inline constexpr uint16_t kDemand = 0xA028;
inline constexpr uint16_t kMode = 0xA02E;
inline constexpr uint16_t kZoneCo2 = 0xA032;
inline constexpr uint16_t kTimer = 0xA035;
inline constexpr uint16_t kFirstPolled = 0xA410; // the fan starts each visit to a node with a write here
inline constexpr uint16_t kButton = 0xA03C;
inline constexpr uint16_t kSensorCo2 = 0xA154;
inline constexpr uint16_t kZoneSetup = 0xA482; // the fan writes 0 while it sets up the zones
inline constexpr uint16_t kLearn = 0x9C86;       // the fan writes 1 to let devices join a zone, and 200 to stop
inline constexpr uint16_t kLearnStatus = 0x9C87;
inline constexpr uint16_t kRemoveNode = 0xA987;
inline constexpr uint16_t kNodeCount = 0xAB7D;
inline constexpr uint16_t kNodeList = 0xAB7E;
} // namespace reg

inline constexpr uint16_t kNone = 0xFFFF; // a register without a value

enum class Function : uint8_t { Read = 0x03, Write = 0x10, Report = 0x66 };

struct Register {
	uint16_t number;
	uint16_t value;
};

// The Modbus part of a tunnel frame. It points into the frame, so it can't outlive it.
struct Rtu {
	uint8_t node;
	uint8_t function; // bit 7 is set for an exception
	Bytes body;       // everything between the function and the CRC

	// Empty if the frame isn't a tunnel frame, or if the CRC is wrong.
	static std::optional<Rtu> parse(const Frame &frame);

	bool is(Function f) const { return function == static_cast<uint8_t>(f); }
	bool isExceptionTo(Function f) const { return function == (static_cast<uint8_t>(f) | 0x80); }
};

uint16_t crc16(Bytes bytes);

Frame readRegisters(uint8_t node, uint16_t first, uint16_t count);          // to the bridge
Frame writeRegister(uint8_t node, uint16_t number, uint16_t value);         // to the bridge
Frame reportRegisters(uint8_t node, std::span<const Register> registers);   // to the fan, at most 8 registers

} // namespace hru
