// SPDX-License-Identifier: GPL-3.0-or-later
// The I2C bus of the emulator build: a program on the computer connects over TCP and plays the fan and the display.
#pragma once

#ifdef HRU_QEMU

#include <cstdint>
#include <span>

namespace emulatedbus {

// Listens on port 8081. Each line is one message in hexadecimal, in both directions. The other side also returns the
// messages of the add-on, because the sniffer sees those too.
void begin();
// False when nothing is connected.
bool send(std::span<const uint8_t> message);

} // namespace emulatedbus

#endif
