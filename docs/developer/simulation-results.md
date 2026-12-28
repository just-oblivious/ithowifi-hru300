# Simulation results of the protocol library

The protocol library ran in a simulation of the unit. The simulation and the test program aren't in this repository.

Last run on 2026-12-28, with the library of `6694be0`: 571 of 572 checks passed. The other one is a [house timer that the fan missed](#a-house-timer-that-the-fan-missed).

## Setup

The library was at the add-on's place on the bus. It got every frame, and its own frames went to the simulated fan or display. The simulated RF bridge refused demands and counted down the zone timers, as the real bridge does.

Each case ran once on a perfect bus. The short cases then ran three times on a bad bus, each time with another random seed, and the two long cases ran once on it. The bad bus had these faults:

| fault | chance |
|---|---|
| A message from the library gets lost. | 15 % |
| The fan falls silent for 0.3 to 1.5 s after a message from the library. | 3 % |
| The library misses a frame on the bus. | 8 % |
| The library gets a damaged frame. | 3 % |

For comparison, 21 of 79 queries failed on a real unit.

## What was tested

| case | result |
|---|---|
| Read everything: status, 68 settings, counters, faults, display, zones, valve positions, and remotes | 7 s on the perfect bus, 50 to 68 s on the bad bus |
| Modes of the house and of both zones, auto-night, and a mode that the fan refuses | passed |
| Changes by a remote, also when the fan missed the message | passed |
| A bridge that doesn't answer | A new mode was reported as `not_confirmed` after about 5 s, and the next command worked. |
| Timers of the house and of both zones | Passed on the perfect bus and on two bad ones. On the third, the fan [missed the house timer](#a-house-timer-that-the-fan-missed). The fan ended the house timer after 10.0 minutes. |
| Demands, with a time limit, and replaced by a sensor's demand | passed |
| All 12 overrides, separately and together, their end by hold time, and their release | passed |
| An override of another program that would never end | the library brought the hold time back |
| All 54 writable settings, and seven writes that have to be refused | passed |
| The desired temperature, changed in the menu of the display | The state had it within 10 s. |
| Filter cleaned and filter replaced | every reset counted once |
| Reading and clearing the fault counters and the fault history | passed |
| Blocked messages | none reached the bus |
| The fan, the display, and the library start together | the first query came after the fan's first request to a node, also on the bad bus |
| Several minutes of mode changes during normal reading | the display didn't restart, and settings 34, 82, and 85 kept their values |
| Learning in the wireless menu and in the zone menu, and clearing all devices | Nothing went to the bridge meanwhile. Commands were refused at once, and an override was renewed. The new list of devices was there within 13 s. |
| Medium for the house with Duo Zone, from high, auto, and low, and then the auto button of the house remote | passed on the perfect bus and on three bad ones. The fan ran at 1116 rpm and stayed in medium for the 40 s of the check. |
| A unit without Duo Zone: low, medium, high, auto, a timer, and a demand for the house | passed on the perfect bus and on three bad ones. The fan ran at 473 rpm without a demand, and at 1271 rpm with 45 %. |
| Recordings of a real unit played into the library: two pairing sessions, a clearing of all devices, and 17 minutes without pairing | The library was silent during pairing and clearing, and never in the 17 minutes. |

Commands that the unit confirmed took 2.7 s on the perfect bus and 3.9 s on the bad bus (median). The slowest took 13 s.

## What the simulation showed

- The override count is -2 after a start of the fan. Releasing everything once sets it to 0.
- An override of a valve that hasn't finished its calibration after a start cancels that calibration. The fan then has the wrong position for that valve.
- The fan returns negative override temperatures as 32-bit numbers, whatever was written.
- The fan doesn't confirm a mode. It writes another mode to the bridge if it refuses one.
- Auto for the house puts both zones in auto only if the house had another mode before.
- During its start, the fan writes medium and then auto to the bridge. A client that sends the medium back stops the zones from going to auto.
- After the simulated start, the bridge keeps medium for the house while the fan runs in auto. The fan ignores a first medium for the house then, because it already has that mode. The real unit sets the house to auto 29 seconds after its start.

### A house timer that the fan missed

The library sends each mode to the fan twice, because the fan doesn't confirm it. On one bad bus, both copies of a house timer got lost. The result was `done` and the state showed the timer, but the fan stayed at 815 rpm. It was still at that speed 20 s later.

The library of 2026-12-26 did the same with these faults on the bus, so the later changes didn't cause it. The bad bus loses 15 % of the messages. On the real unit, 6 of 64,167 messages got no answer in 14.7 hours, so there it is far less likely that both copies get lost.

## The firmware with the simulated fan

The whole firmware of the add-on also ran in QEMU, connected to the simulated fan, an MQTT broker, and Home Assistant. These are the results for the zones, the filter, the faults, and the settings:

| case | result |
|---|---|
| Low, medium, high, auto, and auto-night over MQTT, and high and auto from Home Assistant | The fan and the state had the mode. |
| A demand of 60 % for the living zone | The fan ran faster. |
| A timer for the sleeping zone, ended by a remote | The state showed both changes. |
| A time limit of one minute | Both demands ended. |
| Commands with a wrong value, and overrides and settings before the user allows them | The add-on refused them. Only the modes that the zones already had left it. |
| A power cut of the fan, the display, and the add-on | The add-on sent the demand again after 91 s. |
| A restart of the fan only | The add-on sent the demand again after 42 s. |
| A sensor's first report of 0 after a start | The demand of the add-on stayed. |
| Filter cleaned and filter replaced, over MQTT and from Home Assistant, with the warnings `W01` and `W02` | Each reset counted once, also with two messages at the same time, and the warning went away. |
| A retained reset after a new connection | The add-on refused it. |
| Clearing the fault counts and the fault history after `B02` | passed |
| Writing the desired temperature, over MQTT and from Home Assistant | The fan and the state had the value. |
| Settings with a value outside the range or between two steps, settings that can't be changed, and other settings than the desired temperature over MQTT | The add-on refused them, and no setting left it. |
| Another upper limit for the low speed, from the page | The page got the new range of the low speed. |
| A sensor with the entity ID of an old ithowifi sensor, in Home Assistant 2026.12.3 | Home Assistant refused the ID while the old entity existed. After its removal, the history and the statistics went on under the old ID. |

## What still needs the real unit

[Results on the real unit](real-unit-results.md) lists what has been tested there.

- A restart of the fan alone, without the add-on. The simulated fan puts the zones in auto 9 s after the power is on, and the real fan takes 29 s.
- The registers of most remotes. The simulated bridge has the data of one CO₂ sensor and little of the others.
- Many collisions on the bus. On the real unit there was one in 24 hours, and one in another 14.7 hours.
