# Contribute a change

This page takes you from an idea to a pull request. If you have a problem and no change of your own, [report the problem](../../README.md#report-a-problem) instead.

## Check that the change fits

This firmware supports only the HRU ECO 300, and only add-ons with the I2C sniffer. Open an issue before you work on one of these, because the project leaves them out on purpose:

- the radio of the add-on
- other Itho units
- a REST API for control
- compatibility with the MQTT topics or the websocket of ithowifi
- other settings over MQTT than the desired temperature

Also open an issue first if your change allows a message to the unit that the firmware refuses now.

## Set up the project

1. Install [PlatformIO Core](https://docs.platformio.org/en/latest/core/installation/index.html).
2. Clone the repository, or your fork of it.
3. Make a branch from `develop`:

	```sh
	git switch -c my-change origin/develop
	```

4. Run the unit tests and build the firmware:

	```sh
	pio test -e native
	pio run -e addon
	```

You don't need an add-on for this. PlatformIO downloads the compilers and ESP-IDF on the first build.

## Find the right file

Code that doesn't need the ESP32 belongs in `lib`, where the unit tests can run it. Read [the protocol library](protocol-library.md) before you change `lib/hru300`, and [how the firmware works](firmware.md) before you change `src`.

| To change | Edit | Update as well |
|---|---|---|
| an MQTT command | `lib/addon/src/commands.cpp`, `src/control.cpp` | `test/test_addon`, [MQTT topics](../user/mqtt-topics.md) |
| an entity in Home Assistant | `lib/addon/src/discovery.cpp` | `test/test_addon`, `home-assistant/hru300-card.js` if the card uses the entity, and the page in `docs/user` that names it |
| the description of a setting | `lib/hru300/src/settings.cpp` | [Settings list](../user/settings-list.md) |
| a value in the state | `lib/hru300/src/state.cpp`, `lib/hru300/src/json.cpp` | [MQTT topics](../user/mqtt-topics.md) |
| the web page | `src/index.html` | the page in `docs/user` that describes that screen |
| a path of the web server | `src/web.cpp` | [How the firmware works](firmware.md#the-web-server) |
| a message to the unit | `lib/hru300/src/guard.cpp`, `mayLeave()` in `src/bus_task.cpp` | `test/test_guard`, [What the guard blocks](protocol-library.md#what-the-guard-blocks) |

Add a new file in `src` to `src/CMakeLists.txt`.

## Keep the unit safe

The unit checks little of what it receives. A wrong message can halt the fan, erase its settings, or switch off its frost protection.

- Two checks look at every message to the unit: `check()` in `guard.cpp`, and `mayLeave()` in `bus_task.cpp`. Don't add a way around them, also not for debugging.
- If you allow a new message, test in `test/test_guard` what passes and what doesn't.
- Don't make a setting writable that `settings.cpp` marks as `kFixed`. Some of these drive the valves.
- Give every override a hold time, and change overrides only through `Client`.
- Don't change the moment at which a message goes out without a recording or a test that shows why.
- Report a command as `done` only when the unit has confirmed it. An I2C send without an error proves nothing.

## Keep the way back to ithowifi

The add-on has a USB port for flashing, but most users only update over WiFi. They must always be able to go back without that port.

- Don't change `partitions.csv`.
- Don't write to ithowifi's files or its NVS keys. Store new values in the NVS namespace `hru300`.
- Keep the trial of a new firmware, the rollback, and the access point working. `/update` has to accept ithowifi's firmware.

## Test the change

1. Run `pio test -e native`. Add a test for each change in `lib`.
2. Run `pio run -e addon`, and fix new compiler warnings.
3. If you changed `src`, try it [in the emulator](build-and-test.md#run-the-firmware-in-an-emulator). The unit tests don't cover that part.

### Try it on your own unit

You can send a pull request without this test. Say then that nobody tried the change on a real unit.

1. If the add-on already runs this firmware, [create a debug package](../user/debug.md#create-a-debug-package) on the **Debug** screen. It has the settings of the unit from before your change. If the add-on still runs ithowifi, follow [Install the firmware and go back to ithowifi](../user/install-and-go-back.md) first, with a version without your change.
2. Commit your change, and [make a clean build](build-and-test.md#build-the-firmware), so that the page shows the right version.
3. Under **Firmware**, upload `.pio/build/addon/firmware.bin`. Never upload the result of the `qemu` build, because it has no WiFi.
4. Check the version, the status, and what you changed. If all is well, click **Keep this firmware** within 15 minutes. Otherwise, the add-on goes back to the previous firmware.
5. Create a second debug package, and compare the settings and the fault counts with the first one.
6. Let it run for a few hours, and then open `/api/info`. `uptime` shows whether the add-on restarted, and `heap_min` shows the lowest free memory.

To go back later, click **Start the previous firmware**.

## Prepare the commit

- Format C++ with `.clang-format`.
- Start each new source file with `SPDX-License-Identifier: GPL-3.0-or-later`. Add only dependencies with a license that is compatible with the GPLv3.
- Update the documentation in the same change. `docs/user` covers every MQTT topic, setting, and entity.
- Write the documentation in plain English and short sentences, because many readers aren't native speakers.
- Start the commit message with what the change does, such as "Add a network search". Explain the reason below it if it isn't obvious.

Leave these out of code, tests, documentation, and commit messages:

- **Itho's firmware, code, and algorithms.** Names, message formats, and short descriptions of what a setting does are fine.
- **Private data**, such as passwords, network names, IP and MAC addresses, and the RF IDs of real devices. Recordings and debug packages contain RF IDs, and show when someone was at home. Use made-up values in tests.
- **Build results**, generated files, and firmware files.

## Open a pull request

Open the pull request against `develop`. `main` has only releases. Say in the description:

- what the change does, and why
- how you tested it: unit tests, the emulator, a [test bench](bench-results.md), or a real unit
- for a real unit, the version of the firmware, and whether the unit has Duo Zone
- what users have to change themselves, such as an automation after a new name for an MQTT topic

GitHub then runs the checks **Unit tests** and **Firmware**. The second one fails if the firmware doesn't fit in an app partition. For a pull request from a fork, the checks can wait until the maintainer approves them.

If you work with a coding agent, let it read [AGENTS.md](../../AGENTS.md) first. It has the same rules, and more detail for agents.
