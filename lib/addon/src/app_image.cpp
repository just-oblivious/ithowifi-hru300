// SPDX-License-Identifier: GPL-3.0-or-later
#include "app_image.h"

bool isAppImage(const uint8_t *data, size_t size) {
	constexpr uint8_t kImage = 0xE9;
	constexpr size_t kChip = 12, kDescription = 24 + 8;
	constexpr uint8_t kApp[] = {0x32, 0x54, 0xCD, 0xAB};
	if (size < kAppImageStart || data[0] != kImage)
		return false;
	if (data[kChip] != 0 || data[kChip + 1] != 0) // 0 is the ESP32 itself. The ESP32-S3 and the others have a number.
		return false;
	for (size_t i = 0; i < sizeof kApp; i++)
		if (data[kDescription + i] != kApp[i])
			return false;
	return true;
}
