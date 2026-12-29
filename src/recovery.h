// SPDX-License-Identifier: GPL-3.0-or-later
// Makes sure that a bad firmware can't lock the user out. Many add-ons are out of reach of a cable.
//
// A new firmware is on trial until the user keeps it. The add-on goes back to the previous firmware, in the other app
// partition, when the trial takes too long or when the new firmware restarts too often. This doesn't depend on the
// bootloader, because an update over WiFi doesn't replace it. A trial never goes back to a firmware that kept crashing.
#pragma once

#include <string>

namespace recovery {

// Call this first. It may not return.
void begin();

bool isTrial();
int trialSecondsLeft();
void keep();

// The firmware in the other app partition, or empty if there is none that can start. The first call reads the whole firmware,
// which takes a moment.
std::string previousFirmware();
// Call this when the contents of the other app partition change.
void checkPreviousAgain();
// Starts the other firmware. Returns only if that is impossible.
void startPrevious();
void restart();
// Removes all settings of the add-on and restarts. This firmware stays, or stays on trial.
void clearSettings();

// After several crashes in a row only the network and the updates run.
bool isSafeMode();
bool bootloaderCanRollBack();
const char *resetReason();

} // namespace recovery
