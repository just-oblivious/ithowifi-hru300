// SPDX-License-Identifier: GPL-3.0-or-later
// A message on the I2C service bus:
// [dest] [source] [class high] [class low] [type] [length] [data ...] [checksum]
#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>

namespace hru {

using Bytes = std::span<const uint8_t>;

inline constexpr uint8_t kFan = 0x82;
inline constexpr uint8_t kDisplay = 0x80; // the add-on uses this address too

// Message classes, without bit 15.
namespace cls {
inline constexpr uint16_t kDeviceType = 0x10E0;
inline constexpr uint16_t kStatusFormat = 0x2400;
inline constexpr uint16_t kStatus = 0x2401;
inline constexpr uint16_t kSetting = 0x2410;
inline constexpr uint16_t kFaultCounts = 0x4200;
inline constexpr uint16_t kFaultHistory = 0x4205;
inline constexpr uint16_t kCounters = 0x4210;
inline constexpr uint16_t kOverride = 0x4F30;
inline constexpr uint16_t kDisplayContent = 0x4F31;
inline constexpr uint16_t kMenu = 0x4F33;
inline constexpr uint16_t kTunnel = 0x4F3A;
inline constexpr uint16_t kPairing = 0x4F41; // the wireless menu of the display
} // namespace cls

enum class Type : uint8_t { Query = 4, Report = 5, Change = 6 };

class Frame {
public:
	static constexpr size_t kHeader = 6;
	static constexpr size_t kMaxData = 128;
	static constexpr size_t kMaxSize = kHeader + kMaxData + 1;

	Frame() = default;

	// Builds a frame from the add-on. It sets bit 15 of the class, as the display does. Empty if there is too much data.
	static std::optional<Frame> build(uint8_t dest, uint16_t messageClass, Type type, Bytes data);

	// Takes a complete frame from the bus. Empty if the length or the checksum is wrong.
	static std::optional<Frame> parse(Bytes raw);

	uint8_t dest() const { return bytes_[0]; }
	uint8_t source() const { return bytes_[1]; }
	uint16_t messageClass() const { return static_cast<uint16_t>((bytes_[2] << 8 | bytes_[3]) & 0x7FFF); }
	uint8_t type() const { return bytes_[4]; }
	bool is(uint16_t messageClass, Type type) const {
		return this->messageClass() == messageClass && this->type() == static_cast<uint8_t>(type);
	}
	Bytes data() const { return size_ ? Bytes(bytes_.data() + kHeader, bytes_[5]) : Bytes(); }
	Bytes bytes() const { return Bytes(bytes_.data(), size_); }

	bool operator==(const Frame &other) const;

private:
	std::array<uint8_t, kMaxSize> bytes_{};
	size_t size_ = 0;
};

uint8_t checksum(Bytes bytes);

// Big-endian numbers in message data.
inline uint16_t u16(Bytes b, size_t at) { return static_cast<uint16_t>(b[at] << 8 | b[at + 1]); }
inline uint32_t u32(Bytes b, size_t at) { return static_cast<uint32_t>(u16(b, at)) << 16 | u16(b, at + 2); }

} // namespace hru
