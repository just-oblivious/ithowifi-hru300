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

## Build the firmware

ESP-IDF reads the git revision, so the repository needs at least one commit.

```sh
pio run -e addon
```

The firmware doesn't use the I2C bus yet. `src/main.cpp` only shows that the protocol library compiles for the ESP32.
