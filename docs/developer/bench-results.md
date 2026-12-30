# Results on the bench

On the bench, a Raspberry Pi takes the place of the ventilation unit. The add-on is real, and so are the I2C bus, the WiFi, and the power cuts. This allows tests that an emulator can't do and that could harm a real unit.

All tests are from 2026-12-30, on an add-on with board ID `0x34`. Most ran with `1215686`. The tests of the network, the updates, and the long runs were repeated with `053ceb2`, which has the fix for [what the bench found](#what-the-bench-found). The programs for the bench aren't in this repository.

## Which test shows what

| | runs the firmware | the bus | the unit |
|---|---|---|---|
| [Unit tests](build-and-test.md#run-the-unit-tests) | only the libraries | none | a small script |
| [Simulation](simulation-results.md) | the protocol library | messages in memory | simulated |
| [Emulator](build-and-test.md#run-the-firmware-in-an-emulator) | all of it, without WiFi and the I2C pins | messages over TCP | simulated |
| Bench | all of it, on the real board | real | simulated |
| [Real unit](real-unit-results.md) | all of it, on the real board | real | real |

The fan, the display, and the RF bridge are simulated, so the bench doesn't show how the real ones react. It has no radio devices and no electrical noise from the unit.

## Setup

| part | connection |
|---|---|
| I2C bus | Two GPIO pins of the Pi, on the 3.3 V side of the add-on's bus |
| Power and serial output | A USB port of the Pi, which the Pi can switch off |
| Network | An access point and an MQTT broker on the Pi, without a route to another network |

A program on the Pi makes and reads each edge on the bus, and causes the faults. The simulated fan and display run in real time on another computer.

### Is the bench like the real unit?

| check | bench | real unit |
|---|---|---|
| Messages per second in normal traffic | 27.9 | 30.5 |
| Pause between two messages (median) | 13.7 ms | 15.4 ms |
| Time in which the RF bridge answers the fan (median) | 11.5 ms | 15.7 ms |

The add-on read all of 1,200 random messages of 7 to 96 bytes from the Pi, without an error.

## Commands

The simulated fan, display, and bridge confirmed these results.

| case | result |
|---|---|
| Low, medium, high, and auto for the house and both zones, and auto-night for a zone | The bridge and the fan had each mode. A command took 3.2 s (median) and 4.4 s at most. |
| Demands and timers | The fan ran faster, and slowed down at the end. A sensor's demand replaced the add-on's, and a timer ended in auto. |
| All 12 overrides at once, for 120 s | Active after 2.9 s. The valves and the fan followed, and everything ended by itself. |
| All 54 writable settings, written and put back | Passed. A write took 0.12 s (median). |
| Filter and fault resets, from the page and over MQTT | Each reset counted once. |
| Modes, the desired temperature, and overrides over MQTT | Passed |
| Wrong values, and a retained reset after a restart | The add-on refused them, and nothing reached the unit. |

## Faults on the bus

After each fault, the add-on got a new mode for a zone. A mode was `done` within 20 s in every case, and the add-on never restarted. After each group of tests, all 68 settings of the unit were unchanged.

| fault | what the add-on did |
|---|---|
| The data line or the clock line low for 6.6 ms to 8 s | It waited. |
| The fault of the real unit: a message of the fan stops at byte 53 or 57, and the data line stays low for 495 ms | It waited, as on the real unit. |
| A line that goes low during a message of the add-on | It sent the message again. |
| No acknowledgement from the fan, up to 8 times in a row | It tried again. Some commands were `not_confirmed`, and the next one worked. |
| The fan holds the clock during a message of the add-on | With 0.05 ms, the message came through. With 0.5 to 100 ms, the add-on sent it again. |
| 400 pulses of 1 to 10 µs on one of the lines, during 6 s of normal traffic | Up to 14 messages were damaged. |
| Up to 100,000 start and stop conditions per second, for 3 to 5 s | It waited for a free bus. |
| 200 messages of 67 bytes without a pause | It dropped the messages that it had no room for. |
| Messages of 127 to 262 bytes | It read those of 127 bytes, and counted the longer ones as damaged. |
| 1,440 random or changed messages | The page and `/api/state` stayed valid JSON. |

### Collisions

The Pi started a message in the same moment as the add-on, 25 times for each case. One of the two messages always came through undamaged.

- **The fan's message to the display wins.** The addresses differ, so the first byte decides. The add-on noticed the collision and sent its message again.
- **The display's message to the fan wins.** The addresses are the same, so a later byte decides. The ESP32 reported 24 of the 25 lost messages as sent, and `collisions` in `/api/info` doesn't count them.

A successful I2C send therefore proves nothing. The library sends again what gets no answer, and sends modes and demands to the fan twice.

## Start and power cuts

| case | result |
|---|---|
| The fan, the display, and the add-on get their power together, three times | The add-on had read everything 13 s after its page opened. None of its first 660 messages was damaged. |
| Only the fan and the display restart | The add-on refused valve overrides for the first 97 s. The demand came back. |
| Demands of 30% and 20% before a power cut | The add-on sent both again 90 s after its start. |
| Six short interruptions of the power | It started normally. |
| 54 power cuts around a change of the MQTT settings | The settings were complete each time, either all old or all new. |

## Network

The bus went on during all these tests, and a command worked afterwards.

| case | result |
|---|---|
| 269 changed or incomplete requests, and 12 idle connections | The page still answered after 0.1 s. |
| Seven open pages, then three clients that don't read what they get | The page answered within 0.1 s. |
| 70 commands at once from seven pages | The add-on allows 60, and closed the connection of a page that sent more. |
| Refused commands or requests without a pause, for longer than 20 s | `1215686` restarted, and `053ceb2` doesn't. See [What the bench found](#what-the-bench-found). |
| 10% packet loss, with a delay of 30 ms | Commands took up to 4.9 s. |
| 30% packet loss, with a delay of 100 ms | Commands took up to 12.6 s. |
| No MQTT broker for 25 s | The page kept working. The add-on was connected again 9 s after the broker was back. |
| No WiFi network for 30 s | The add-on was connected again 18 s after the network was back. |
| No WiFi network for longer | The access point started after a minute, and a phone (played by the Pi) could stay connected to it. The add-on was on its own network 19 s after that was back, and stopped the access point. |

## Long runs

**Everything at once, for an hour.** The add-on got 873 random commands, nearly a third of them wrong on purpose, and 69 bursts of 20 more. Meanwhile, the bench caused about 680 faults on the bus and in the network.

- Every command got a result, after 1.3 s (median) and 17.8 s at most. Eight were `not_confirmed`.
- The fan, the bridge, and the page had the same modes at each of the 21 checks.
- All settings of the unit were unchanged.
- The add-on didn't restart. At least 48 kB of memory stayed free.

**A recording of the real unit, for 15 minutes.** The add-on read 27,962 of the 28,049 messages and sent nothing. The playback itself damages about 2 in 1,000.

## Installation and recovery

| case | result |
|---|---|
| An empty chip with only this firmware, flashed over USB | The access point was there after 9 s. The setup, an update over WiFi, and the way back worked. |
| The same, but nobody sets it up | After 15 minutes, it had no other firmware to go back to, and kept its access point on. |
| From ithowifi 3.4.0-beta5 to this firmware over WiFi | It started 8 s after the upload, on trial and with the WiFi settings of ithowifi. |
| Back to ithowifi, with **Go back** or an upload | ithowifi started, and its file with the WiFi settings hadn't changed. |
| Six power cuts during an upload | The old firmware started each time, and then took the whole file. |
| Uploads that are damaged, too short, or something else | The add-on refused them. |
| A damaged file of this firmware on the page of ithowifi | ithowifi refused it. |
| The installed firmware damaged in the flash | The bootloader started the other one. With both damaged, the board had to be flashed over USB. The settings stayed. |
| A new firmware that nobody keeps | The old one was back after 15 minutes. |
| A new firmware that crashes during its trial | The old one was back after 22 s. The log named the crash. |
| A firmware that crashes at every start after the user has kept it | The previous one was back after six crashes, in 129 s. |

### The Fail safe button

A person held the button for these tests.

| case | result |
|---|---|
| Held while the add-on starts | The page opened without the password, and took a new one. The access point was on, and the WiFi and MQTT settings stayed. |
| Released | The add-on recognized its board after 11 s. |
| The next normal start | Only the new password worked. |
| Pressed while the firmware runs | Nothing happened. |
| Held while ithowifi starts | ithowifi erased its files, including its WiFi settings. This firmware then started its access point with the default name and password. |

## What the bench found

Clients that never stop sending could restart the add-on. Refused commands from one page, or requests for the state from four clients, kept one processor core busy for 20 s, and the task watchdog took that for a hang. The web server now [rests five times a second](firmware.md#clients-that-stop-halfway-or-never-stop).

The ESP32 also misses some [collisions](#collisions). That didn't need a change.

## What still needs the real unit

- The behavior of the real fan, display, and bridge after a fault on the bus
- Radio devices, such as remotes and sensors
- `053ceb2` for longer than a few hours
