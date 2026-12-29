// SPDX-License-Identifier: GPL-3.0-or-later
// Recognizes a firmware file from its first bytes, before the update erases anything.
#pragma once

#include <cstddef>
#include <cstdint>

// The header of the file, the header of its first segment, and the description of the app.
constexpr size_t kAppImageStart = 24 + 8 + 256;

// Whether these bytes are the start of an app for the ESP32, such as this firmware or ithowifi. A bootloader has the same
// header, but no description of an app. This doesn't find damage further on in the file.
bool isAppImage(const uint8_t *data, size_t size);
