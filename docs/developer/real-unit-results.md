# Results on the real unit

Tests on 2026-12-24 and in the night after it, with an add-on with board ID `0x34` in an HRU ECO 300 with Duo Zone. The unit had a broken intake temperature sensor, so it was in frost protection with fault 52 (`B02`).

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
| Override of the outside air temperature with 12.3 °C for 60 s, sent over MQTT | `d8a2238` | The fan used the value about 6 s after it confirmed the override. The fault cleared and heat recovery started. The override ended after a minute, and frost protection came back. |
| The same override for 10 minutes, sent again, then released with `null` and with **Release overrides** | `d8a2238` | The second message restarted the hold time. The fan went back to its sensor about 6 s after each release. The add-on didn't apply a value of 71 °C. |
| Entities in Home Assistant 2026.12.3 | `d8a2238` | They appeared after the login to the broker. They were gone after the discovery prefix was cleared. |
| Modes over MQTT: low, auto, and auto-night for the living zone, high and auto for the sleeping zone, high and auto for the house | `eae92cc` | The bridge confirmed each one. High brought the fan from 814 to 2246 rpm. Auto-night for the living zone took the sleeping zone along within a second, and so did the return to auto. |
| Demand of 45 % for the living zone, together with the mode, then ended with `null` | `eae92cc` | The valve of the living zone opened to 61 %. After `null`, the fan went from 1319 to 823 rpm. |
| Timers of 10 minutes for both zones and the house at the same time | `eae92cc` | The bridge ended those of the zones after 591 and 588 s, and the fan ended that of the house after 600 s. All went to auto, and the zones kept their demands. |
| Power cut of 130 s with demands of 30 % and 20 % | `eae92cc` | The add-on sent both demands again 94 s after the power was back, and the fan went from 820 to 1430 rpm. |
| Desired indoor temperature from 21 to 21.5 °C over MQTT, and back to 21 | `ad416b3` | The fan confirmed each value. A write took 28 ms, including the reading before and after it. The add-on didn't apply a value of 26 °C. After a restart of the add-on, all 68 settings had the same values as before the test. |

All 68 settings and the filter counters kept their values in the tests with `2cb37bd` and `f70ff42`. The tests with `eae92cc` sent only modes, demands, timers, and one override. The filter and fault resets were not tested on the unit, and the desired indoor temperature is the only setting that was written.

An earlier version, `8aa320d`, crashed after 86 minutes because the web server ran out of stack. `2cb37bd` fixes this.

## Messages on the bus

- The add-on recorded 326,000 messages in three hours. About 3 per minute were damaged, both with and without queries. The complete message followed within 30 ms in 179 of 183 cases. Nearly all of these are the same three pieces, `82`, `FF`, and `82 80`, when the bridge answers the fan. The bridge then sends the whole message about 2 ms later. The add-on doesn't cause them.
- The fan answered queries after 4 ms (median) and after 13 ms at most, in a shorter test with `8aa320d`.

## Remotes and sensors

| Device | `0x9C55` and `0x9C56` | High byte of `0x9C41` |
|---|---|---|
| CO₂ sensor, `VMS-12C39` | `0x00010028` | `0x00` |
| RFT Auto | 0 | `0x63` |
| Remotes of ithowifi | 0 | `0x00` or `0x63` |

The add-on calls every device with type 0 an RFT. The RFT Auto is the only remote of that family in these tests, so whether the others also give 0 and `0x63` is unknown. The radio messages of an RFT Auto start with `0x63` too.

After a power cut, `0x9CA4` counts from the start of the bridge for a device that it hasn't heard yet. The signal strength in `0x9CAD` has no value until then.

`0xA03C` keeps the last button that someone pressed on the device. A mode that the add-on writes to the bridge doesn't change it. The bridge does pass that mode on to the remote. After High was pressed on the remote of the sleeping zone and the add-on set the zone to auto, `0xA03C` still gave 3 (high), but the LEDs of the remote showed auto.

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

With the broken sensor, every start added one to the count of the fault.
