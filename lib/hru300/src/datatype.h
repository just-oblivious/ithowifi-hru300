// SPDX-License-Identifier: GPL-3.0-or-later
// The datatype byte that the fan sends along with a number: bit 7 is the sign, bits 6 to 4 are the width, and bits 3 to 0
// choose the scale.
#pragma once

#include "frame.h"

namespace hru {

struct Datatype {
	uint8_t code = 0;

	bool isSigned() const { return code & 0x80; }
	bool isFloat() const { return (code & 0x70) == 0x70; }
	size_t width() const; // in bytes, 0 when unknown
	double scale() const;

	// The real value of a raw number that is width() bytes wide.
	double decode(uint32_t raw) const;
	// The raw number, or empty when the value doesn't fit.
	std::optional<uint32_t> encode(double value) const;
};

} // namespace hru
