// SPDX-License-Identifier: GPL-3.0-or-later
// The add-on's board. It was designed by the ithowifi project, which also found out how to recognize it.
#pragma once

#include <cstdint>

#include <soc/gpio_num.h>

namespace hardware {

inline constexpr gpio_num_t kMasterSda = GPIO_NUM_27;
inline constexpr gpio_num_t kMasterScl = GPIO_NUM_26;
inline constexpr gpio_num_t kSnifferSda = GPIO_NUM_14;
inline constexpr gpio_num_t kSnifferScl = GPIO_NUM_25;

void begin();

// Reads the pins that tell the boards apart.
uint8_t detect();
// The board for units like the HRU 300, with the I2C sniffer.
bool isSupported(uint8_t id);

// Someone holds the board's fail-safe button.
bool isFailSafe();
void showNetwork(bool connected);

} // namespace hardware
