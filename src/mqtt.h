// SPDX-License-Identifier: GPL-3.0-or-later
// Publishes the state of the unit to an MQTT broker, and lets Home Assistant find it.
#pragma once

#include <mqtt_settings.h>

namespace mqtt {

void begin();

const MqttSettings &settings();
// Checks, stores and applies new settings. Empty when that worked, else what is wrong.
std::string store(const MqttSettings &settings);

bool isConnected();
// What the client is doing, for the user.
const char *status();

} // namespace mqtt
