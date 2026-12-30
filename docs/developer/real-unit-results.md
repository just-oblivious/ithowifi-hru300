# Results on the real unit

Tests from 2026-12-24 to 2026-12-30, with an add-on with board ID `0x34` on an HRU ECO 300 with Duo Zone. The unit had a broken intake temperature sensor, so without an override it was in frost protection with fault 52 (`B02`).

## Results

| Test | Version | Result |
|---|---|---|
| Update from ithowifi over WiFi | `f70ff42` | The firmware answered 11 s after the start of the upload. It used ithowifi's WiFi settings. |
| Firmware that hangs at the start | `a800601` | The bootloader brought ithowifi back in about 30 s. |
| Three hours of recording, 20 minutes with queries and 10 minutes without in turns | `2cb37bd` | No restart and no lost connection. The free memory stayed at about 119 kB. |
| Two power cuts, one with queries from the first second | `2cb37bd` | With queries, the display missed the fan's first call and answered the second one, a second later. |
| Power cut with queries that wait for the fan | `f70ff42` | The display answered the first call. The add-on received no damaged message in three minutes. |
| **Start the previous firmware** | `2cb37bd` | ithowifi recognized the unit 29 s later and had its own settings. |
| Upload of ithowifi on the page of this firmware | `f70ff42` | The upload took 13 s. ithowifi recognized the unit 38 s after the start of the upload and had its own settings. |
| Override of the outside air temperature with 12.3 °C for 60 s, sent over MQTT | `d8a2238` | The fan used the value about 6 s after it confirmed the override. The fault cleared and heat recovery started. After a minute, frost protection came back. |
| The same override for 10 minutes, sent again, then released with `null` and with **Release overrides** | `d8a2238` | The second message restarted the hold time. The fan went back to its sensor about 6 s after each release. The add-on didn't apply a value of 71 °C. |
| Entities in Home Assistant 2026.12.3 | `d8a2238` | They appeared after the login to the broker. They were gone after the discovery prefix was cleared. |
| Modes over MQTT: low, auto, and auto-night for the living zone, high and auto for the sleeping zone, high and auto for the house | `eae92cc` | The bridge confirmed each one. High brought the fan from 814 to 2246 rpm. The sleeping zone followed the living zone to auto-night and back to auto within a second. |
| Demand of 45 % for the living zone, together with the mode, then ended with `null` | `eae92cc` | The valve of the living zone opened to 61 %. After `null`, the fan went from 1319 to 823 rpm. |
| Timers of 10 minutes for both zones and the house at the same time | `eae92cc` | The bridge ended those of the zones after 591 and 588 s, and the fan ended that of the house after 600 s. All went to auto, and the zones kept their demands. |
| Power cut of 130 s with demands of 30 % and 20 % | `eae92cc` | The add-on sent both demands again 94 s after the power was back, and the fan went from 820 to 1430 rpm. |
| Desired indoor temperature from 21 to 21.5 °C over MQTT, and back to 21 | `ad416b3` | The fan confirmed each value, and a write with its readings took 28 ms. The add-on didn't apply a value of 26 °C. After a restart of the add-on, all 68 settings had the same values as before the test. |
| 24 hours, with modes, demands, and an override from Home Assistant | `0a496a2` | No restart. Of 104,467 messages from the add-on, 12 got no answer. The connection to MQTT dropped twice and was back within 25 ms. The free memory was about 84 kB, and 19 kB at its lowest. |
| Update over WiFi | `a0b664d` | The upload took 10 s, and the add-on was back 6 s later. All 68 settings had the same values as before. |
| **Refresh from the unit** and **Create the package** | `a0b664d` | The package was complete after 58 s. A new reading of all 68 settings gave the same values as before. |
| Medium for the house for 5 minutes, then auto | `a0b664d` | The unit confirmed both. The house stayed in medium, with the fan at 1109 to 1125 rpm. |
| Power cut of 150 s with a remote and two CO₂ sensors | `a0b664d` | The fan and the bridge still had the same list of devices. All settings had the same values as before. |
| Normal use after that power cut | `a0b664d` | After four and a half hours, the interrupt watchdog restarted the add-on while the sniffer followed the bus. The cause on the bus is unknown, but a data line that stayed low for a second gave the same crash in the emulator. Since `6729802`, the sniffer stops in time, and later versions [didn't restart](#the-data-line-stays-low-for-half-a-second) when the line stayed low. |
| 20, 40, and 60 commands at once that only read, and the page opened three times with a full log | `a0b664d` | The add-on answered every command and didn't restart. The free memory was 35 kB at its lowest. |
| Wireless **LEARN** open for 52 s, without pairing a device | `f5f550e` | The operating mode was **Pairing** until 2 s after the end. Meanwhile the add-on sent only status queries, the query for the active overrides, and the renewal of an override. The settings and the list of remotes were the same afterwards. |
| A start with the **Fail safe** button held | `f5f550e` | The page asked for no password, and a new one could be set without the old one. After the next restart, only the new password worked. |
| A fixed address, and back to an automatic one | `f5f550e` | The add-on was back within 4 s each time, also under its own name, and connected to the broker. It refused an invalid address. |
| A wrong WiFi password, then **Use ithowifi's WiFi settings** on the access point, with an iPhone | `f5f550e` | The access point started, the page loaded at its address, and the search found the network. The iPhone didn't open the page by itself. The add-on then connected with ithowifi's settings. |
| The first-time setup without ithowifi's WiFi settings, with an iPhone | `61787e6` | The iPhone opened the page by itself, and the search found the network. The add-on was on the network after 73 s, and the setup with MQTT was finished two minutes later. A test build ignored ithowifi's settings for this. |
| A restart of the add-on with the page open | `6f4429b` | The page showed a warning and connected again by itself. In earlier versions, it froze without a warning. |
| 14.7 hours of normal use | `6f4429b` | No restart, and no failed request in 855 checks. Of 64,167 messages from the add-on, 6 got no answer. The free memory stayed between 83 and 89 kB, and was 55 kB at its lowest. We stopped this run by hand. |
| Update over WiFi | `6694be0` | All 68 settings had the same values as before, and there was no new fault. |
| 48 hours of normal use | `6694be0` | No restart, no new fault, and no failed request in 2,873 checks. The add-on sent 206,819 messages and counted 35 without an answer. All 68 settings had the same values as before. The free memory went from 89 to 88 kB, and was 63 kB at its lowest. |

All 68 settings and the filter counters kept their values in the tests with `2cb37bd` and `f70ff42`. The tests with `eae92cc` sent only modes, demands, timers, and one override. The filter and fault resets were not tested on the unit, and only three settings were written: the desired indoor temperature and, on 2026-12-30 with `6694be0`, the two CO₂ limits for good and poor air quality. The limits went from 1400 and 1600 ppm to 600 and 800 ppm and back. The unit kept the changed values during a power cut of 150 s.

An earlier version, `8aa320d`, crashed after 86 minutes because the web server ran out of stack. `2cb37bd` fixes this.

## Messages on the bus

- The add-on recorded 326,000 messages in three hours. About 3 per minute were damaged, both with and without queries, so the add-on doesn't cause them. Nearly all of these are the same three pieces, `82`, `FF`, and `82 80`, when the bridge answers the fan. In 179 of 183 cases, the complete message followed within 30 ms.
- In 24 hours, the add-on received 2.7 million messages, of which 0.14 % were damaged. In the 48 hours with `6694be0`, it received 5.4 million, of which 0.13 % were damaged.
- Reading all registers of the bridge took 62 and 64 s with three devices. The zones took about 48 s of that.
- The fan answered queries after 4 ms (median) and after 13 ms at most, in a shorter test with `8aa320d`.

### The data line stays low for half a second

In the 14.7 hours with `6f4429b`, the data line of the bus stayed low five times, for 491 to 496 ms each. The add-on didn't restart, and the unit went on by itself.

A Raspberry Pi on the bus then recorded four more of these cases:

- Each began while the fan sent the display a message of class `0x4F3A` with 67 bytes. The message stopped at byte 53, 53, 55, or 57.
- The add-on wasn't sending at those moments.
- The fan then sent the message again. In two of the four cases, it first waited until it saw something else on the bus, 0.24 s and 1.8 s later.

In the 48 hours with `6694be0`, the data line stayed low another seven times, for 492 to 495 ms each. The add-on recovered each time without a restart.

About twice an hour, the fan breaks off a message and sends it again. In about 1 of 13 times, the data line then stays low. The fan also broke off a message in the 6 minutes in which a test build of the add-on sent nothing at all, so the fault doesn't need messages from the add-on. These tests don't show whether such messages make it more frequent, or whether the connected add-on has an electrical effect.

## Remotes and sensors

| Device | `0x9C55` and `0x9C56` | High byte of `0x9C41` |
|---|---|---|
| CO₂ sensor, `VMS-12C39` | `0x00010028` | `0x00` |
| RFT Auto | 0 | `0x63` |
| Remotes of ithowifi | 0 | `0x00` or `0x63` |

The add-on calls every device with type 0 an RFT. The RFT Auto is the only remote of that family in these tests, so whether the others also give 0 and `0x63` is unknown. The radio messages of an RFT Auto start with `0x63` too.

After a power cut, `0x9CA4` counts from the start of the bridge for a device that it hasn't heard yet. The signal strength in `0x9CAD` has no value until then.

`0xA03C` keeps the last button that someone pressed on the device, also when the add-on sets another mode. The bridge does pass that mode on to the remote. After High on the remote of the sleeping zone and auto from the add-on, `0xA03C` still gave 3 (high), but the LEDs of the remote showed auto.

## Overrides

After ithowifi's last override was released, the hold time kept counting down with no override on. The fan's count of overrides was still above 0, because ithowifi had written the override more than once. New overrides worked in this state.

## The start of the unit

The times count from the start of the add-on, which gets its power from the fan.

| Time | Event |
|---|---|
| 1.2 s or earlier | The fan answers queries. |
| 6.1 s | The fan sends its first message, a call to the display. |
| 6.4 s | The display answers, and the fan asks for its nodes. |
| 6.7 s | The fan sets the house and both zones to medium. |
| 29.4 s | The fan sets the house and both zones to auto. |
| About 75 s | The zone valves are in their normal positions. |

With the broken sensor, every start without an override added one to the count of the fault. On 2026-12-26, Home Assistant sent the override again 13 s after the power was back. After three minutes the count was still the same, but it went up by one within the same hour.
