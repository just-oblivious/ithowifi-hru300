# Build and test the firmware

You need [PlatformIO Core](https://docs.platformio.org/en/latest/core/installation/index.html). PlatformIO downloads the compilers and ESP-IDF 5.5 on the first build.

## Run the unit tests

The unit tests run on your computer, without an ESP32:

```sh
pio test -e native
```

To run one group of tests, name its directory:

```sh
pio test -e native -f test_client
```

| directory | what it tests |
|---|---|
| `test/test_messages` | Building and decoding messages. The frames come from a real unit or from simulation. |
| `test/test_guard` | The check on every outgoing frame. |
| `test/test_client` | Commands, retries, and restarts, against a small scripted unit. |
| `test/test_addon` | The I2C decoder, the buffer for the first messages, the DNS answers of the access point, the checks on the `Origin` and `Host` headers, the list of allowed domains, the JSON output with invalid UTF-8, the check on IP addresses, the storage format of the settings, the MQTT settings and commands, and the entities for Home Assistant. |

## Build the firmware

ESP-IDF reads the git revision, so the repository needs at least one commit.

```sh
pio run -e addon
```

The version number is the git revision, but PlatformIO only updates it in a clean build. Before you build a firmware for an add-on, commit your changes and run `pio run -e addon -t fullclean`.

If `sdkconfig.defaults` changed, also after a `git pull`, delete `sdkconfig.addon` before you build. PlatformIO keeps the old options in that file, and `fullclean` doesn't remove it. For the `qemu` build, the file is `sdkconfig.qemu`.

The result is `.pio/build/addon/firmware.bin`. It has to stay below 1,966,080 bytes, the size of an app partition.

[How the firmware works](firmware.md) describes its parts.

## What GitHub builds

`.github/workflows/build.yml` runs the unit tests and builds the firmware for every pull request and for every push to `main` or `develop`. It fails if the firmware doesn't fit in an app partition. The firmware stays available for 14 days at the bottom of the page of that run.

Releases have a [semantic version](https://semver.org). Every release before 1.0.0 is a beta, and GitHub shows it as a pre-release. From 1.0.0 on, these numbers go up:

| number | when |
|---|---|
| major, `2.0.0` | Users have to change something, such as their automations after a change of an MQTT topic or an entity. |
| minor, `1.1.0` | There is something new, and everything that worked still works. |
| patch, `1.0.1` | It only fixes mistakes. |

Before 1.0.0, a new minor version can also ask users to change something. The release notes then have to say so.

To make a release:

1. Merge `develop` into `main` with a pull request.
2. Put a tag on that commit of `main`, such as `v0.1.0`, and push the tag. The tag becomes the version number.
3. Wait for `.github/workflows/release.yml`. It builds the firmware again and makes a draft release with `firmware.bin`, `firmware.elf`, and their checksums.
4. Check the draft and its notes on GitHub, and publish it.

Keep `firmware.elf` with the release. You need it to [read a crash](firmware.md#after-a-crash).

## Run the firmware in an emulator

Espressif's version of QEMU runs the firmware without a board. The emulator has a network card instead of WiFi, and its I2C pins are always low. The sniffer starts, but it never sees a message by itself. Use the emulator for the start, the updates, the recovery, the web page, and MQTT.

```sh
pio run -e qemu
```

Never flash the result of this build. It has no WiFi.

To start it, you need a 4 MB file with the contents of the flash chip:

| offset | content |
|---|---|
| `0x1000` | `bootloader.bin` |
| `0x8000` | `partitions.bin` |
| `0xE000` | `ota_data_initial.bin` |
| `0x10000` | `firmware.bin` |
| `0x3D0000` | A LittleFS image with ithowifi's `wifi.json`. Without it, the network card stays off. |

```sh
qemu-system-xtensa -nographic -no-reboot -machine esp32 \
	-drive file=flash.bin,if=mtd,format=raw \
	-global driver=timer.esp32.timg,property=wdt_disable,value=true \
	-nic user,model=open_eth,hostfwd=tcp:127.0.0.1:8080-:80
```

The emulator build has a replacement for the I2C bus on TCP port 8081. A program that connects to it plays the fan and the display. Each line is one message in hexadecimal, in both directions. The program also has to return the messages of the add-on, because the sniffer sees those too.

To play back recorded messages, post them to `/sniffer`, one message in hexadecimal per line. Only the emulator build has this path. Without messages the state of the unit is empty, and a test then misses mistakes that need real data.

The page is then at `http://127.0.0.1:8080`. Keep `-no-reboot`, and start QEMU again after a restart of the firmware. QEMU doesn't reset the interrupts of its network card, and the firmware then crashes at its next start.
