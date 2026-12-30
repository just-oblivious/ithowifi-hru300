// SPDX-License-Identifier: GPL-3.0-or-later
#include "bus_task.h"
#include "control.h"
#include "emulated_bus.h"
#include "hardware.h"
#include "log.h"
#include "login.h"
#include "memory.h"
#include "mqtt.h"
#include "network.h"
#include "recovery.h"
#include "web.h"

extern "C" void app_main() {
	memory::begin();
	eventlog::begin();
	recovery::begin(); // before anything that can crash
	hardware::begin();
	const bool failSafe = hardware::isFailSafe();
	// Before the network, because the first messages after a power cut are over by the time that WiFi connects.
	if (!recovery::isSafeMode())
		bus::begin();
	control::begin();
	network::begin(failSafe);
	if (!recovery::isSafeMode())
		mqtt::begin();
	login::begin(failSafe);
	web::begin();
#ifdef HRU_QEMU
	emulatedbus::begin();
#endif
}
