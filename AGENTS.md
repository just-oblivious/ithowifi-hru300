# Instructions for agents

This is firmware for the ithowifi add-on, an ESP32 board for the Itho Daalderop HRU ECO 300 ventilation unit. The add-on sits outside the unit, on a Y-splitter in the cable between the display and the main unit, and shares their I2C bus. It supports only the HRU ECO 300, with and without Duo Zone, and only add-ons with the I2C sniffer. It uses PlatformIO and ESP-IDF 5.5, without Arduino.

The unit checks little of what it receives. A wrong message can halt the fan, erase its settings, or switch off its frost protection. Read [Safety](#safety) before you change anything that sends a message.

## Build and test

```sh
pio test -e native                  # all unit tests, on your computer
pio test -e native -f test_guard    # one group of tests
pio run -e addon                    # the firmware for the add-on
```

- After every change to code, run the unit tests and build `addon`. Fix new compiler warnings.
- `.pio/build/addon/firmware.bin` has to stay below 1,966,080 bytes.
- The unit tests don't cover `src/`, which includes the web page. To try those parts without a board, [run the `qemu` build](docs/developer/build-and-test.md#run-the-firmware-in-an-emulator). Never flash that build, because it has no WiFi.
- In your report, say what you tested and how. Don't say that something works on a real unit if nobody tried it there.

## Where things are

| path | content |
|---|---|
| `lib/hru300` | The protocol: messages, polling, commands, retries, and the guard. It has no ESP32 dependencies. |
| `lib/addon` | Other code that the unit tests can run, such as the MQTT commands and the entities for Home Assistant. |
| `src` | The firmware: the I2C bus, WiFi, MQTT, storage, updates, and the web server. |
| `src/index.html` | The whole web page. It loads nothing from elsewhere, because the add-on has to work without internet. |
| `home-assistant` | The dashboard card for Home Assistant. It has the entity IDs that come from the names in `lib/addon/src/discovery.cpp`. |
| `test` | The unit tests. |
| `docs/user`, `docs/developer` | The documentation. |

Before you change one of these parts, read its description:

- [The protocol library](docs/developer/protocol-library.md), for `lib/hru300`
- [How the firmware works](docs/developer/firmware.md), for `src`

## Safety

- Every message to the unit passes `check()` in `lib/hru300/src/guard.cpp`. Never add a way around it, also not for debugging.
- Don't loosen the guard unless the maintainer asked for that change. If you allow a new message, add tests to `test/test_guard` for what passes and what doesn't.
- Never send a mode code that `isSafeMode()` refuses, or a demand above 100. Both can halt the fan.
- Never make a setting writable that `lib/hru300/src/settings.cpp` marks as `kFixed`. Some of these drive the valves.
- Check a setting against the range that the fan reports, and read it back after the write.
- Give every override a hold time. Change overrides only through `Client`, because the fan counts them and a wrong count can leave one on forever.
- Send only queries and reads until the add-on has recognized the unit. Overrides and settings also need the permission of the user.
- Don't change the moments at which messages go out without a reason from a recording or a test. An answer at the wrong moment can overwrite a setting of the fan.
- An I2C send without an error proves nothing. Report a command as `done` only when the unit has confirmed it.

## The way back to ithowifi

The add-on has a USB port for flashing, but most users only update over WiFi. A user must always be able to go back without that port.

- Don't change `partitions.csv`.
- Never write to ithowifi's files or its NVS keys. Our own values are in the NVS namespace `hru300`.
- Keep the trial of a new firmware, the rollback, and the access point working. `/update` has to accept ithowifi's firmware.

## Out of scope

Don't add these without a request from the maintainer:

- the radio of the add-on
- other Itho units
- a REST API for control
- compatibility with the MQTT topics or the websocket of ithowifi
- other settings over MQTT than the desired temperature

## Code

- Start each new source file with `SPDX-License-Identifier: GPL-3.0-or-later`. Add only dependencies with a license that is compatible with the GPLv3.
- Format C++ with `.clang-format`.
- A task has only a few kB of stack. Put large objects on the heap.
- Put code that doesn't need the ESP32 in `lib`, and write unit tests for it.
- Don't commit build results, generated files, or firmware files.

## Itho's intellectual property

Don't add Itho's firmware, code, or algorithms, in any form. This also applies to comments, tests, documentation, and commit messages. Names, message formats, and short descriptions of what a setting does are fine.

## Private data

Don't commit passwords, network names, the IP or MAC addresses of a real network, or the RF IDs of real devices. Recordings and debug packages contain RF IDs, and show when someone was at home. Use made-up values in tests and examples.

## Documentation

- Update the documentation in the same change as the code. The user documentation covers every MQTT topic, setting, and entity.
- Keep instructions for users in `docs/user`, and explanations of the code in `docs/developer`.
- Write plain English in short sentences. Many readers aren't native speakers.
- Use the skills [technical-writing](https://skillmd.com/skills/cursor/technical-writing) and [unslop](https://skillmd.com/skills/cursor/unslop) for all documentation, if you have them. Apply `technical-writing` first, and then `unslop` to the result.
- Use the names from the page and the MQTT topics, and use one name for each thing.
- Say it when something was tested only in simulation.

## Git

- Make each feature in its own branch from `develop`, and merge it back with a pull request. `main` has only releases.
- Releases have a semantic version, and every release before 1.0.0 is a beta. If a change means that users have to change something, such as an MQTT topic, say so in the pull request.
- Start a commit message with what the change does, such as "Add a network search". Explain the reason below it if the reason isn't obvious.
- Ask the maintainer before you push to this repository, make a release, or rewrite commits that were pushed.

## The real unit

Ask the maintainer before each flash of an add-on, each restart of it, and each command to a real unit. People live with that ventilation, and a running test can depend on it.
