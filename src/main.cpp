// SPDX-License-Identifier: GPL-3.0-or-later
#include "bus_task.h"
#include "hardware.h"
#include "log.h"
#include "network.h"
#include "recovery.h"
#include "web.h"

extern "C" void app_main() {
	eventlog::begin();
	recovery::begin(); // before anything that can crash
	hardware::begin();
	network::begin(hardware::isFailSafe());
	web::begin();
	if (!recovery::isSafeMode())
		bus::begin();
}
