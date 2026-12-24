// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <optional>

#include "network.h"

// Reads the WiFi settings of ithowifi from its file system. It never writes there: ithowifi formats a file system that it
// can't read, and then all its settings are gone.
std::optional<network::Settings> readIthowifiSettings();
