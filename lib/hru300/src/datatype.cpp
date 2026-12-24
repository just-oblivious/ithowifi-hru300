// SPDX-License-Identifier: GPL-3.0-or-later
#include "datatype.h"

#include <bit>
#include <cmath>

namespace hru {

size_t Datatype::width() const {
	switch (code & 0x70) {
	case 0x00: return 1;
	case 0x10: return 2;
	case 0x20: return 4;
	case 0x70: return 4;
	case 0x50: return code == 0x5B ? 2 : 0;
	default: return 0;
	}
}

double Datatype::scale() const {
	static constexpr double scales[] = {1, 10, 100, 1e3, 1e4, 1e5, 1e6, 1e7, 1e8, 0.1, 0.01, 1, 1, 1, 256, 2};
	return code == 0x5B ? 16 : scales[code & 0x0F];
}

double Datatype::decode(uint32_t raw) const {
	if (isFloat())
		return std::bit_cast<float>(raw);
	switch (width()) {
	case 1: return (isSigned() ? static_cast<int8_t>(raw) : static_cast<uint8_t>(raw)) / scale();
	case 2: return (isSigned() ? static_cast<int16_t>(raw) : static_cast<uint16_t>(raw)) / scale();
	default: return (isSigned() ? static_cast<double>(static_cast<int32_t>(raw)) : static_cast<double>(raw)) / scale();
	}
}

std::optional<uint32_t> Datatype::encode(double value) const {
	const size_t bytes = width();
	if (bytes == 0 || !std::isfinite(value))
		return std::nullopt;
	if (isFloat())
		return std::bit_cast<uint32_t>(static_cast<float>(value));
	const double raw = std::round(value * scale());
	const double span = std::ldexp(1.0, static_cast<int>(8 * bytes));
	const double low = isSigned() ? -span / 2 : 0;
	if (raw < low || raw >= low + span)
		return std::nullopt;
	const uint32_t mask = bytes == 4 ? 0xFFFFFFFFu : (1u << (8 * bytes)) - 1;
	return static_cast<uint32_t>(static_cast<int64_t>(raw)) & mask;
}

} // namespace hru
