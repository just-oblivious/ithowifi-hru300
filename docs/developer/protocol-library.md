# The protocol library

`lib/hru300` reads the unit and carries out commands. It has no ESP32 dependencies and does no input or output of its own, so the same code runs in the firmware, in the unit tests, and in simulation.

## Files

| file | contents |
|---|---|
| `frame` | A message on the I2C service bus, with its checksum. |
| `datatype` | The conversion between raw numbers and real values. |
| `modbus` | The Modbus frames that the fan and the RF bridge exchange. |
| `settings`, `overrides` | The settings and overrides that the firmware supports, with their names and keys. |
| `state` | Everything that the library knows about the unit, and the decoding of replies. |
| `guard` | The check that every outgoing frame has to pass. |
| `bus` | The moments at which a message can be sent. |
| `client` | Polling, retries, and commands. |
| `jobs` | The steps of each command and each reading. |
| `json` | The state as JSON, for MQTT and the web page. |

## Interface

The code around the library implements `Host` and calls two functions of `Client`:

| function | purpose |
|---|---|
| `Client::onFrame(frame, at)` | Gets every frame on the bus, including the add-on's own. |
| `Client::tick(now)` | Runs at least every 2 ms. |
| `Host::send(frame)` | Puts a frame on the bus. |
| `Host::onResult(result)` | Gets the outcome of a command. |
| `Host::onChange(part)` | Reports which part of `Client::state()` changed. |

Times are in microseconds from any starting point. The library isn't thread-safe, so one task has to make all calls.

Commands such as `setMode` return an id. `onResult` reports one of these outcomes for that id:

| outcome | meaning |
|---|---|
| `done` | The fan or the bridge confirmed the command. |
| `sent` | The library sent the command, but the fan can't confirm it. This applies to demands, to changes sent to the fan with `inject`, and to **Filter replaced** when both filter counters are already 0. |
| `refused` | The library sent no change to the unit. |
| `not_confirmed` | The library got no confirmation, or the unit kept its old value. The command may still have had an effect. |

The client refuses commands for any unit other than an HRU ECO 300. It accepts every version of the fan's firmware, but it was tested only with version 10, which is v3.11.2. Version 10 has a new setting 30, so all later settings have another number in older versions. For those versions, the client therefore ignores settings from 30 up and refuses to write them (`knowsSetting()`). An override of the fan speed needs setting 53, so it isn't available there either.

The client also refuses overrides and changes of settings until the firmware calls `allowOverridesAndSettings(true)`. On a unit that it knows, the client corrects the modes and demands of the zones by itself.

## Timing

The add-on shares address `0x80` with the display, so frames for the display arrive between the add-on's replies. The library accepts a reply only if its class and its index match the query.

| situation | behavior |
|---|---|
| Message to the fan | Sent after 2 ms without traffic, and not while the fan waits for an answer from the bridge. |
| Message to the bridge | Sent 10 to 22 ms after a request of the fan, once that request is answered. Retries move this moment by 3 or 6 ms. |
| Reading a zone | The same, and at most 100 ms after the fan has gone on to another node. A later answer can overwrite one of the fan's settings. |
| Reading the house without Duo Zone | Right after the fan's write to `0xA410`, which starts each of its visits to node 2. |
| No reply from the fan | 500 ms timeout and a 300 ms pause. A command tries 10 times. A poll tries 4 times and comes back after 15 s. |
| No reply from the bridge | The same timeout and pause, with 8 tries. The list of remotes takes 5 tries for each reading of a device, and `readRegisters` takes 3. |

## When the bridge is silent

A message to the bridge has to follow an answer from the bridge to the fan. If the fan asks but gets no answer for 5 s, that moment doesn't come, and the client sets `State::bridgeSilent`. It then skips the readings of the zones and the remotes, and ends every message to the bridge at once instead of trying it 8 times. Otherwise those attempts would keep the client from reading the fan for minutes.

A mode or a timer starts with a reading of the zone or the house, so it ends as `not_confirmed`. Demands, overrides, settings, and resets go only to the fan, so they still work. The client reads the zones again within a second of the first answer.

## Units without Duo Zone

The fan then polls only node 2, the house. When it has done so for 5 s, the client sets `State::house` but not `State::duoZone`, and refuses commands for the zones.

The fan stores each answer about a node at the register of its own last request, also when it isn't waiting for an answer. After each round it waits for about 0.8 s, but an answer in that pause overwrites its demand and mode. In simulation, the fan then ran at its highest speed. A round starts with a write of the fan's own values, so an answer does no harm there.

## Silence during pairing

A message to the bridge while the fan pairs devices can cost the fan an answer. The client notices pairing by these signs:

- The display sends class `0x4F41` with `00 FE` (learn) or `00 EE` (clear all).
- The fan uses register `0x9C86` or `0x9C87` of a zone, or `0xA987`, `0xAB7D`, or `0xAB7E` of the bridge.

Pairing ends 2 s after the last sign, so the client doesn't depend on a message that says so. The fan also reads its list of devices when it starts, which gives about 2 s of silence.

During pairing, `Client::transmit` lets only overrides and the query for the status pass, because an override would otherwise end after its hold time. The client refuses all other commands with `Reason::Pairing`. A command that was running ends as `not_confirmed`, and its change may have reached the unit. Zone set-up blocks only modes, demands, and timers.

Afterwards the client reads the zones and the list of devices with their names again, and gives the fan its modes and the add-on's demands again.

## Procedures that need more than one message

**Modes.** The bridge gets a new mode first and the fan gets the same mode word after it, twice. The fan doesn't confirm a mode, so `done` means that the bridge has it. If both messages to the fan get lost, the fan doesn't follow, as [one simulated house timer](simulation-results.md#a-house-timer-that-the-fan-missed) showed. If the fan refuses a mode, it gives the bridge another one. The client therefore reads the zone at the end, and sends the mode to the fan again after that reading. A zone's mode goes out once more after the next one. The fan ignores a mode word that it already has. If neither message to the fan could leave, because the bus is stuck for example, the outcome is `not_confirmed`, and the client sends the mode after the next reading. A timer of the house is the exception. The fan would start it too late, so you have to set it again.

If the bridge doesn't confirm the mode, the fan still gets it, the outcome is `not_confirmed`, and the client writes it to the bridge again after each reading of the zone. The client stops when a remote has set another mode.

**Demands.** The bridge refuses to store a demand, so only the fan gets it. The last demand counts, whether it came from the add-on, a remote, or a sensor. There is one exception. After a start, each sensor reports a demand of 0 when the bridge first hears it, and the client then sends the add-on's demand again.

A demand counts only when its message has left. Otherwise the outcome is `not_confirmed`, and the old demand stays. The client tries again after 10 s to give the fan a demand that it has lost, and after 30 s to end a demand that has reached its limit. During zone set-up it sends no demands at all, and does this afterwards.

**Timers of a remote.** Two messages say that a remote has started a timer. The bridge reports the mode of the house or the zone, and the remote reports the minutes. In a recording, the minutes came about a second after the mode. The minutes don't say what they are for, so the client uses them for the house only if the house went to its timer within 5 s of them.

**Restart of the fan.** The fan forgets its demands. The real fan puts the zones in auto about 23 s after its first request, so the client sends the demands of the add-on 35 s after the restart. It never sends the fan a mode word that the fan itself gave the bridge, because the fan can have moved on since.

**Overrides.** The fan counts the messages that switch an override on or off, and stops the hold time when a release brings that count to 0. A wrong count can leave an override on forever. After a start the count is -2. The client therefore releases everything before the first override, reads an override before it repeats a write, and checks at the end that the hold time counts down. If the hold time stands still, the client releases every override.

**Valve overrides.** After a start the fan drives its four valves to their end stops, one after another. This took about 45 s in simulation. An override during that time cancels the move of its valve, and the fan then has the wrong position until its next start. The client refuses valve overrides for 90 s after its own start and after each start of the fan that it notices.

The client notices a start of the fan when the fan asks for its nodes again. In simulation, this takes 6.8 s, but the fan already answers messages after 1.7 s. To close that gap, the client also looks at how long the fan has asked nothing. In five hours of recordings, the longest pause was 1.22 s.

| Time without a request from the fan | Override of a valve |
|---|---|
| more than 1.5 s | The command waits. |
| more than 4 s | The client refuses it. A command that had already sent something releases all overrides and ends as `not_confirmed`. |

**Filter resets.** The fan counts each message as a cleaning. The client reads the counters before it sends a second one.

**Settings.** The fan stores most values without checking them. The client reads the setting first, compares the new value with the range that the fan reports, writes it, and reads it back. A value has to be on a step of the range as well. The range of a fan speed depends on other settings, so the client reads all fan speeds again after it has changed one. It does the same when the display changes a setting in its menu, and reads all settings once an hour.

**Long readings.** `readSettings` and `readRegisters` need many messages. They read one part at a time and put the rest at the end of the queue, so commands and polls go in between. `readRegisters` asks only for registers that a scan of the real unit has found, because one missing register makes the whole read fail. Each zone has one safe moment in each round of the fan. On the real unit with three devices, `readRegisters` took about a minute, of which the zones took 48 s. Pairing ends both.

## What the guard blocks

The guard refuses every message that changes something and that it doesn't know. It also refuses these queries, which aren't read-only:

- class `0x4F38`, which halts the fan
- class `0x4F33` for menu 3, which starts the zone set-up
- classes `0x4F35`, `0x4F36`, `0x4F37`, `0x4F40`, and `0x4ABC`, which belong to updates, restarts, and the radio
- settings and overrides with an unusual length, and more than 16 registers at once

`Client::inject` sends a frame for debugging, also while the client is paused. The frame passes through the same guard and waits for the same moments as every other frame, because a zone that is read at the wrong moment can overwrite a setting of the fan. It goes out once, without retries. `inject` refuses changes of overrides, because the client has to count them. Settings need the same permission as elsewhere.
