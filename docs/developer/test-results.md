# Test results

This page lists what was tested, how, and what went wrong. Five marks show the method. The unit tests have the mark `code`, and tests on a real unit have the mark `live`, so that "unit" on its own always means the ventilation unit.

| mark | what runs | the bus | the ventilation unit |
|---|---|---|---|
| `code` | only the libraries, in the [unit tests](build-and-test.md#run-the-unit-tests) | none | a small script |
| `simulation` | the protocol library | messages in memory | simulated |
| `emulator` | the whole firmware in [QEMU](build-and-test.md#run-the-firmware-in-an-emulator), without WiFi and the I2C pins | messages over TCP | simulated |
| `bench` | the whole firmware on a real add-on | real | simulated by a Raspberry Pi and another computer |
| `live` | the whole firmware on a real add-on | real | a real HRU ECO 300 with Duo Zone, in a house |

Each method is closer to the real thing than the one above it. Only `live` shows how the real fan, display, and RF Bridge react. The RF Bridge is the part of the unit that talks to the remotes and the sensors. A mark means that the method covered at least part of the row. Where the results differ, the text names the method.

## Commands

| what | tested with | result |
|---|---|---|
| Modes of the house and both zones, with auto-night for a zone | `code` `simulation` `emulator` `bench` `live` | The RF Bridge confirmed each mode. Live, high brought the fan from 814 to 2246 rpm. On the bench, a command took 3.2 s (median) and 4.4 s at most. |
| Medium for the house with Duo Zone | `simulation` `bench` `live` | The house stayed in medium. The fan ran at 1116 rpm in simulation, and at 1109 to 1125 rpm live. |
| A mode that the fan refuses | `code` `simulation` | passed |
| Changes by a remote | `code` `simulation` `emulator` | The state showed them, in simulation also when the fan missed the message. |
| Demands, their time limit, and their end by a sensor's demand | `code` `simulation` `emulator` `bench` | passed |
| A demand of 45 % for the living zone, ended with `null` | `live` | The valve of the zone opened to 61 %. After `null`, the fan went from 1319 to 823 rpm. |
| Timers | `simulation` `emulator` `bench` `live` | They ended in auto. Live, timers of 10 minutes for the house and both zones took 588 to 600 s. In simulation, the fan [missed one house timer](#a-house-timer-that-the-fan-missed). |
| Override of the outside air temperature | `code` `simulation` `bench` `live` | Live, the fan used the value 6 s after it confirmed the override, the fault cleared, and heat recovery started. It went back to its sensor after the hold time or a release. |
| All 12 overrides at once | `simulation` `bench` | They were active after 2.9 s on the bench, and ended by themselves. |
| An override of another program that would never end | `simulation` | The library brought the hold time back. |
| The desired temperature | `simulation` `emulator` `bench` `live` | The fan confirmed each value. Live, a write with its readings took 28 ms. |
| The two CO₂ limits | `simulation` `bench` `live` | Live, the unit kept 600 and 800 ppm during a power cut of 150 s. The old values are back. |
| All 54 writable settings, written and put back | `simulation` `bench` | Passed. On the bench, a write took 0.12 s (median). |
| A change in the menu of the display | `code` `simulation` | The state had it within 10 s, except in [some cases on a bad bus](#failed-checks-in-simulation). |
| Filter and fault resets | `simulation` `emulator` `bench` | Each reset counted once, also with two messages at the same time. |
| Wrong values, and changes without permission | `code` `emulator` `bench` `live` | The add-on refused them, and nothing reached the unit. Live, only 71 °C for an override and 26 °C for the desired temperature were tried. |
| A retained reset after a new connection or a restart | `emulator` `bench` | The add-on refused it. |
| A unit without Duo Zone | `code` `simulation` | Passed. In simulation, the fan ran at 473 rpm without a demand, and at 1271 rpm with 45 %. |
| Pairing and clearing devices | `code` `simulation` `live` | The library sent nothing to the RF Bridge meanwhile. In simulation, the new list was there within 13 s. Live, **LEARN** was open for 52 s, without pairing a device. |

In simulation, reading everything took 7 s on a perfect bus, and 50 to 68 s on a bad one. A command that the unit confirmed took 2.7 s and 3.9 s (median).

## Faults on the bus

On the bench, a mode was `done` within 20 s after every fault, the add-on never restarted, and all 68 settings stayed the same.

| fault | tested with | what the add-on did |
|---|---|---|
| The data line low for about half a second, after the fan broke off a message | `bench` `live` | It waited, and went on by itself. See [The data line stays low](#the-data-line-stays-low-for-half-a-second). |
| The data line or the clock line low for 6.6 ms to 8 s | `bench` | It waited. |
| A line that goes low during a message of the add-on | `bench` | It sent the message again. |
| Lost messages and answers | `code` `simulation` `bench` | It tried again. Some commands were `not_confirmed`, and the next one worked. |
| An RF Bridge that doesn't answer | `code` `simulation` | A mode was `not_confirmed` after about 5 s in simulation. The next command worked. |
| The fan holds the clock during a message of the add-on | `bench` | With 0.05 ms, the message came through. With 0.5 to 100 ms, the add-on sent it again. |
| 400 pulses of 1 to 10 µs on one line, during 6 s of traffic | `bench` | Up to 14 messages were damaged. |
| Up to 100,000 start and stop conditions per second, for 3 to 5 s | `bench` | It waited for a free bus. |
| 200 messages of 67 bytes without a pause | `bench` | It dropped the messages that it had no room for. |
| Messages of 127 to 262 bytes | `bench` | It read those of 127 bytes, and counted the longer ones as damaged. |
| 1,440 random or changed messages | `bench` | The page and `/api/state` stayed valid JSON. |

### Collisions

On the bench, the Pi started a message in the same moment as the add-on, 25 times for each case. One of the two messages always came through undamaged.

- **The fan's message to the display wins.** The addresses differ, so the first byte decides. The add-on noticed the collision and sent its message again.
- **The display's message to the fan wins.** The addresses are the same, so a later byte decides. The ESP32 reported 24 of the 25 lost messages as sent, and `collisions` in `/api/info` doesn't count them.

A successful I2C send therefore proves nothing. The library sends again what gets no answer, and sends modes and demands to the fan twice.

Collisions are rare live. The add-on counted one in 24 hours, one in another 14.7 hours, and three in two runs of 48 hours.

### The data line stays low for half a second

About twice an hour, the real fan breaks off a message and sends it again. In about 1 of 13 times, the data line then stays low for 491 to 496 ms. This happened five times in 14.7 hours, seven times in one run of 48 hours, and twice in another. The add-on recovered each time without a restart.

A Raspberry Pi on the bus recorded four of these cases:

- Each began while the fan sent the display a message of class `0x4F3A` with 67 bytes. The message stopped at byte 53, 53, 55, or 57.
- The add-on wasn't sending at those moments.
- In two cases, the fan sent the message again only after it saw something else on the bus, 0.24 s and 1.8 s later.

The fan also broke off a message in the 6 minutes in which a test build sent nothing at all, so the fault doesn't need messages from the add-on. These tests don't show whether such messages make it more frequent, or whether the connected add-on has an electrical effect.

An earlier version, `a0b664d`, restarted once in normal use because the interrupt watchdog stopped the sniffer. The cause on the bus is unknown, but a data line that stayed low for a second gave the same crash in the emulator. Since `6729802`, the sniffer stops in time.

## Start and power cuts

| what | tested with | result |
|---|---|---|
| The fan, the display, and the add-on start together | `code` `simulation` `bench` `live` | The first query waits for the fan's first request to a node. Live, the display answered the fan's first call. When an earlier version sent queries from the first second, the display missed that call and answered the next one, a second later. |
| Demands before a power cut | `emulator` `bench` `live` | The add-on sent them again after 90 to 94 s. |
| Only the fan restarts | `code` `simulation` `emulator` `bench` | The demand came back, after 42 s in the emulator. |
| A sensor's first report of 0 after a start | `code` `emulator` | The demand of the add-on stayed. |
| Valve overrides during the start of the fan | `code` `simulation` `bench` | The add-on [refused them](#a-valve-override-while-the-fan-starts), on the bench for the first 97 s. |
| A power cut of 150 s with a remote and two CO₂ sensors | `live` | The fan and the RF Bridge still had the same list of devices. |
| Six short interruptions of the power | `bench` | The add-on started normally. |
| A power cut while the add-on stores settings | `simulation` `emulator` `bench` | The settings were [either all old or all new](#a-power-cut-while-the-add-on-stores-settings). |

### A valve override while the fan starts

The simulated fan answers messages 1.7 s after its start, but it first asks for its nodes after 6.8 s. Until `452c1da`, the library noticed the start only then, so an override in between could skip the calibration of a valve.

In simulation, overrides of one or more valves went out at moments from 2.5 s before a restart of the fan to 7.1 s after it.

| | before | after the fix |
|---|---|---|
| Cases on the perfect bus | 40 | 100 |
| Cases on a bad bus | 40 | 200 |
| A valve override reached the fan during its start | 64 | 0 |
| A valve ended in a wrong position | 20 | 0 |

All 20 wrong positions were on the bad bus, and the library had reported each override as `done`. Lost messages had delayed commands that were already running. The simulated sleeping zone valve starts close to its end stop, so a skipped calibration of that valve hardly shows in this test.

### A power cut while the add-on stores settings

ESP-IDF's code for NVS ran on a computer, with a simulated flash chip. The power went before each operation on the flash, and halfway through each one, while a value of 60 to 700 bytes replaced another one.

| type of the value | power cuts | old value there | new value there | both lost |
|---|---|---|---|---|
| blob | 4174 | 3069 | 946 | 159 |
| string | 3156 | 2534 | 622 | 0 |

The add-on therefore stores its settings as strings. No settings were lost in 27 power cuts in the emulator and 54 on the bench.

## Network and web page

| what | tested with | result |
|---|---|---|
| Entities in Home Assistant 2026.12.3 | `code` `emulator` `live` | They appeared after the login to the broker, and were gone after the discovery prefix was cleared. In the emulator, a sensor kept its history under the entity ID of an old ithowifi sensor. |
| A wrong WiFi password, and the first-time setup, with an iPhone | `live` | The access point started, and the search found the network. The page opened by itself in one of the two tests. |
| A fixed address, and back to an automatic one | `live` | The add-on was back within 4 s each time. |
| Invalid IP addresses | `code` `emulator` `live` | The add-on refused them. |
| Requests that change something, with the default list of allowed domains | `code` `emulator` `live` | Live, the add-on accepted them at its IP address, `ithowifi-hru300`, `ithowifi-hru300.local`, and `ithowifi-hru300.lan`. It refused them at `ithowifi-hru300.example.com` and `example.com`, and from another website. |
| A changed or empty list of allowed domains | `code` `emulator` | The add-on refused the names at every domain outside the list. Its IP address and its `.local` name worked also with an empty list. It refused an invalid list and kept the old one. |
| New WiFi or MQTT settings in a full NVS partition | `emulator` | The add-on reported the error, and kept all its old settings. |
| Settings that an earlier version stored | `emulator` | The add-on used them. |
| Removing the add-on's own settings, with **Use ithowifi's WiFi settings** or **Clear add-on settings** | `emulator` | No settings of the add-on came back. |
| A command that arrives 30 ms before the broker stops | `emulator` | The add-on dropped it, and didn't send it later. |
| No broker for 25 s, and no WiFi for 30 s | `bench` | The page kept working without the broker. The add-on was connected again 9 s and 18 s after they were back. |
| No WiFi for longer | `bench` | The access point started after a minute. The add-on was on its own network 19 s after that was back, and stopped the access point. |
| Packet loss of 10 % with a delay of 30 ms, and of 30 % with 100 ms | `bench` | Commands took up to 4.9 s and 12.6 s. |
| 269 changed or incomplete requests, and 12 idle connections | `bench` | The page still answered after 0.1 s. |
| Seven open pages, then three clients that don't read what they get | `bench` | The page answered within 0.1 s. |
| Many commands at once | `bench` `live` | Live, the add-on answered 60 at once that only read, with 35 kB of memory free at the lowest. On the bench, it closed the connection of a page that sent more than it allows. |
| Commands or requests without a pause, for longer than 20 s | `bench` | The add-on restarted. Since `053ceb2`, it [doesn't](firmware.md#clients-that-stop-halfway-or-never-stop). |
| New pages, one after another | `emulator` | All 201 got the whole state. Before a fix, 19 of 57 didn't. |
| The faults 56 to 59 on the page | `emulator` | The page named the valve for each fault. |
| A restart of the add-on with the page open | `live` | The page showed a warning and connected again by itself. |
| Reading all settings again, and creating a debug package | `live` | The package was complete after 58 s. |

## Installation and recovery

| what | tested with | result |
|---|---|---|
| From ithowifi to this firmware over WiFi | `bench` `live` | It used the WiFi settings of ithowifi. On the bench, it started 8 s after the upload. Live, it answered 11 s after the start of the upload. |
| Back to ithowifi, with the previous firmware or an upload | `bench` `live` | ithowifi still had its own settings. Live, it recognized the unit after 29 and 38 s. |
| Update of this firmware over WiFi | `bench` `live` | Live, the upload took 10 s, and the add-on was back 6 s later. |
| An empty chip, flashed over USB | `bench` | The access point was there after 9 s, and the setup worked. Without a setup, the access point stayed on. |
| Power cuts during an upload | `bench` | The old firmware started each of the six times. |
| Uploads that are damaged, too short, or something else | `code` `bench` | The add-on refused them. ithowifi also refused a damaged file of this firmware. |
| The installed firmware damaged in the flash | `bench` | The bootloader started the other one. With both damaged, the board had to be flashed over USB. The settings stayed. |
| A new firmware that nobody keeps | `bench` | The old one was back after 15 minutes. |
| A new firmware that crashes or hangs during its trial | `bench` `live` | The old one was back after 22 s (crash, bench) and about 30 s (hang, live). |
| A firmware that crashes at every start after the user has kept it | `bench` | The previous one was back after six crashes, in 129 s. |
| A start with the **Fail safe** button held | `bench` `live` | The page took a new password without the old one. After the next normal start, only the new one worked. On the bench, the add-on recognized its board 11 s after the release. |
| The **Fail safe** button pressed while the firmware runs | `bench` | Nothing happened. |
| The **Fail safe** button held while ithowifi starts | `bench` | ithowifi erased its files, including its WiFi settings. This firmware then started its access point with the default name and password. |

## Long runs

| run | tested with | result |
|---|---|---|
| Three hours of recording, `2cb37bd` | `live` | No restart and no lost connection |
| 24 hours, with commands from Home Assistant, `0a496a2` | `live` | No restart. Of 104,467 messages from the add-on, 12 got no answer. The lowest free memory was 19 kB. |
| 14.7 hours of normal use, `6f4429b` | `live` | No restart, and no failed request in 855 checks. Of 64,167 messages, 6 got no answer. The lowest free memory was 55 kB. |
| 48 hours of normal use, `6694be0` | `live` | No restart, no new fault, and no failed request in 2,873 checks. Of 206,819 messages, 35 got no answer. The lowest free memory was 63 kB. |
| 48 hours of normal use, `e1f93f7` | `live` | No restart, no new fault, and no failed request in 2,848 checks. Of 207,126 messages, 34 got no answer. The lowest free memory was 57 kB. The add-on lost the MQTT broker once, and was connected again after 15 s. |
| An hour with 873 random commands, 69 bursts of 20 more, and about 680 faults on the bus and in the network | `bench` | No restart. Every command got a result, after 1.3 s (median) and 17.8 s at most. Eight were `not_confirmed`. The fan, the RF Bridge, and the page had the same modes at all 21 checks. |
| A recording of the real unit, for 15 minutes | `bench` | The add-on read 27,962 of the 28,049 messages. The playback itself damages about 2 in 1,000. |
| Recordings of two pairing sessions, a clearing of all devices, and 17 minutes without pairing | `simulation` | The library was silent during pairing and clearing, and never in the 17 minutes. |

An earlier version, `8aa320d`, crashed live after 86 minutes because the web server ran out of stack. `2cb37bd` fixes this.

## Failed checks in simulation

All of these were on a bad bus, which loses 15 % of the library's messages, and the library from before the latest changes fails them too:

- The fan [missed a house timer](#a-house-timer-that-the-fan-missed).
- The library didn't notice a temperature that was changed on the display. With 16 other random seeds, it missed the change with 3. It then reads the setting within an hour.
- A cleared device stayed in the list of the simulated RF Bridge.

In the last runs, 947 of 950 checks passed.

### A house timer that the fan missed

The library sends each mode to the fan twice, because the fan doesn't confirm it. On one bad bus, both copies of a house timer got lost. The result was `done` and the state showed the timer, but the fan was still at 815 rpm 20 s later. Live, this is far less likely, because only 6 of 64,167 messages got no answer in 14.7 hours.

## What the tests showed about the ventilation unit

### Messages on the bus

These results are `live`:

- In two runs of 48 hours with 5.4 million messages each, 0.13 % and 0.14 % of the messages were damaged. This happens with and without queries, so the add-on doesn't cause it. Nearly all are the same three pieces, `82`, `FF`, and `82 80`, when the RF Bridge answers the fan. In 179 of 183 cases, the complete message followed within 30 ms.
- Reading all registers of the RF Bridge took 62 and 64 s with three devices. The zones took about 48 s of that.
- The fan answered queries after 4 ms (median) and after 13 ms at most.

The traffic on the bench is close to that of the real unit:

| check | `bench` | `live` |
|---|---|---|
| Messages per second in normal traffic | 27.9 | 30.5 |
| Pause between two messages (median) | 13.7 ms | 15.4 ms |
| Time in which the RF Bridge answers the fan (median) | 11.5 ms | 15.7 ms |

### The start of the unit

These times are `live`. They count from the start of the add-on, which gets its power from the fan.

| time | event |
|---|---|
| 1.2 s or earlier | The fan answers queries. |
| 6.1 s | The fan sends its first message, a call to the display. |
| 6.4 s | The display answers, and the fan asks for its nodes. |
| 6.7 s | The fan sets the house and both zones to medium. |
| 29.4 s | The fan sets the house and both zones to auto. The simulated fan does this after 9 s. |
| About 75 s | The zone valves are in their normal positions. |

The unit had a broken intake temperature sensor, so without an override it was in frost protection with fault 52 (`B02`). Every start without an override added one to the count of that fault. After one start, Home Assistant sent the override again 13 s after the power was back. The count was the same three minutes later, but it went up by one within the hour.

### Modes and overrides

- Auto for the house puts both zones in auto only if the house had another mode before (`simulation`).
- During its start, the fan writes medium and then auto to the RF Bridge. A client that sends the medium back stops the zones from going to auto (`simulation`).
- After the simulated start, the RF Bridge keeps medium for the house while the fan runs in auto. The fan then ignores a first medium for the house (`simulation`).
- The fan returns negative override temperatures as 32-bit numbers, whatever was written (`simulation`).
- After ithowifi's last override was released, the hold time kept counting down with no override on. The fan's count was still above 0, because ithowifi had written the override more than once. New overrides worked in this state (`live`).

### Remotes and sensors

These registers are from the real unit (`live`):

| device | `0x9C55` and `0x9C56` | high byte of `0x9C41` |
|---|---|---|
| CO₂ sensor, `VMS-12C39` | `0x00010028` | `0x00` |
| RFT Auto | 0 | `0x63` |
| Remotes of ithowifi | 0 | `0x00` or `0x63` |

The add-on calls every device with type 0 an RFT. The RFT Auto is the only remote of that family in these tests, so whether the others also give 0 and `0x63` is unknown. The radio messages of an RFT Auto start with `0x63` too.

After a power cut, `0x9CA4` counts from the start of the RF Bridge for a device that it hasn't heard yet. The signal strength in `0x9CAD` has no value until then.

`0xA03C` keeps the last button that someone pressed on the device, also when the add-on sets another mode. The RF Bridge does pass that mode on to the remote. After High on the remote of the sleeping zone and auto from the add-on, `0xA03C` still gave 3 (high), but the LEDs of the remote showed auto.

## Versions and setup

The programs for the simulation and the bench aren't in this repository. The add-on on the bench and the live one both have board ID `0x34`.

| tested with | version | date |
|---|---|---|
| `simulation` | `6694be0`, and then the changes to valve overrides, demands, and timers | 2026-12-28 and 2026-12-29 |
| `emulator` | several | network, page, and settings on 2026-12-29, allowed domains on 2026-12-30 |
| `bench` | `1215686`. The tests of the network, the updates, and the long runs were repeated with `053ceb2`. | 2026-12-30 |
| `live` | see below | 2026-12-24 to 2027-01-01 |

| live version | what was tested |
|---|---|
| `a800601` | a firmware that hangs at the start |
| `2cb37bd` | the recording, two power cuts, and the way back to ithowifi |
| `f70ff42` | the installation, a power cut, and an upload of ithowifi |
| `d8a2238` | the override, and the entities in Home Assistant |
| `eae92cc` | modes, demands, timers, and a power cut of 130 s |
| `ad416b3` | the desired temperature |
| `0a496a2` | 24 hours |
| `a0b664d` | an update, the debug package, medium for the house, a power cut of 150 s, and many commands at once |
| `f5f550e` | **LEARN**, the **Fail safe** button, a fixed address, and a wrong WiFi password |
| `61787e6` | the first-time setup, with a test build that ignored ithowifi's settings |
| `6f4429b` | a restart with the page open, and 14.7 hours |
| `6694be0` | an update, 48 hours, and the CO₂ limits |
| `a9cb35a` | an update, and the default list of allowed domains |
| `e1f93f7` | 48 hours |

All 68 settings had the same values before and after the live tests with `2cb37bd`, `f70ff42`, `ad416b3`, `6694be0`, `a9cb35a`, and `e1f93f7`, and after the update, the debug package, and the power cut with `a0b664d`.

In simulation, each case ran once on a perfect bus. The short cases then ran three times on a bad bus with these faults, each time with another random seed:

| fault | chance |
|---|---|
| A message from the library gets lost. | 15 % |
| The fan falls silent for 0.3 to 1.5 s after a message from the library. | 3 % |
| The library misses a frame on the bus. | 8 % |
| The library gets a damaged frame. | 3 % |

On the bench, two GPIO pins of the Pi are on the 3.3 V side of the add-on's bus. The Pi makes and reads each edge, causes the faults, and switches the power of the add-on. It is also the access point and the MQTT broker.
