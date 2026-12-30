# MQTT topics

`hru300` is the base topic. You can change it on the add-on's page.

The add-on retains every message except those on `hru300/result`, so a new subscriber gets the latest values at once. It publishes a topic when a value in it changes, with at least one second between two messages.

| Topic | Content |
|---|---|
| `hru300/availability` | `online` or `offline`. It is `offline` when the add-on isn't connected, or when the fan hasn't reported its status for a minute. |
| `hru300/device` | the type, the versions, and the features of the unit, see [Device](#device) |
| `hru300/status` | temperatures, flows, fan speed, valves, faults, counters, and the content of the display, see [Status](#status) |
| `hru300/zone/house` | mode, demand, and timer of the whole house |
| `hru300/zone/living`, `hru300/zone/sleeping` | the same for a zone, with its CO₂ level and the position of its valve, only with Duo Zone |
| `hru300/overrides` | the time left, and the value of each override, or `null` when it is off |
| `hru300/remotes` | a list of the [remotes and sensors](#remotes-and-sensors) that the unit knows |
| `hru300/settings` | the value and the range of the desired indoor temperature, the only [setting](settings.md) that the add-on publishes |
| `hru300/result` | the outcome of a command |

The add-on listens to these topics:

| Topic | Content |
|---|---|
| `hru300/zone/house/set`, `hru300/zone/living/set`, `hru300/zone/sleeping/set` | [sets a mode, a demand, or a timer](#zone) |
| `hru300/overrides/set` | [sets or releases overrides](#overrides) |
| `hru300/filter/set` | `cleaned` or `replaced`, see [Reset the filter warning and the fault history](filter-and-faults.md) |
| `hru300/faults/set` | `clear_counters` or `clear_history` |
| `hru300/settings/set` | `{"desired_temperature": 21.5}`, see [Change a setting of the unit](settings.md) |

Each takes a message of at most 512 bytes. The add-on refuses a retained command, because it can't tell how old it is. If more than 8 commands arrive at the same moment, it drops the rest without a result. If 16 commands already wait for the unit, it refuses the next one with the reason `too many commands are waiting`. It also drops commands that still wait when it loses the broker, so they don't run later.

Every message from the add-on except `availability` is a JSON object, and `remotes` is a JSON list. A value that the unit doesn't have is `null`.

## Device

| Key | Content |
|---|---|
| `type` | `HRU ECO 300` or `unknown` |
| `hardware`, `firmware` | the versions of the fan's hardware and firmware |
| `supported` | whether the add-on supports the unit |
| `tested` | whether the add-on was tested with this version of the fan's firmware |
| `duo_zone` | whether the unit has Duo Zone |
| `setup` | whether the unit pairs devices or sets up its zones |
| `live_valves` | whether the fan reports the positions of the zone valves |
| `bridge_answers` | whether the RF Bridge answers. If it doesn't, the zones and the remotes can be old. |

## Status

`hru300/status` has these keys. A temperature is `null` when its sensor is broken. The counters, the faults, and `display` are missing until the add-on has read them.

| Key | Content |
|---|---|
| `fault` | the number of the [fault](#fault), or 0 |
| `mode` | `standby`, `error`, `pairing`, `setup`, `heat_recovery`, `heat_recovery_balanced`, `frost_protection`, `frost_protection_reduced`, `cold_recovery`, or `summer_bypass` |
| `intake_temperature` | the outside air after the frost valve, or the value of an override, in °C |
| `outside_temperature` | the separate outside sensor, in °C |
| `supply_temperature`, `extract_temperature`, `exhaust_temperature` | °C |
| `supply_setpoint` | the desired supply temperature, in °C |
| `supply_flow`, `extract_flow`, `flow_setpoint` | m³/h |
| `supply_mass_flow`, `extract_mass_flow` | kg/h |
| `fan_speed` | rpm |
| `fan_speed_relative`, `fan_speed_absolute` | % |
| `bypass_open`, `frost_valve_open` | 0 to 100 % |
| `frost_hours` | the number of hours with air that was too cold |
| `frost_speed_reduction` | rpm |
| `frost_sample_timer` | minutes |
| `frost_hysteresis`, `control_hysteresis` | K |
| `cooling_timer`, `heating_timer` | hours |
| `extract_probe_heated`, `supply_probe_heated` | the heated sensors of the probes that measure the flows, in °C |
| `adjusting` | `true` while the unit adjusts itself |
| `humidity`, `co2` | the highest value that the unit gets from its sensors, in % and ppm, or `null` without a sensor |
| `fan_current_raw`, `fan_current_setpoint_raw` | numbers with an unknown unit |
| `run_time`, `lifespan` | hours |
| `filter_days`, `filter_cleanings` | the days since the filter was cleaned or replaced, and the number of cleanings since it was replaced |
| `fault_counts` | how often `B01`, `B02`, `B03`, `B04`, `B05`, and `E01` occurred, in that order |
| `fault_history` | the latest faults, at most 5. Each has the text of the `fault` and the run time in `hours` at that moment. |
| `display` | the icons, the LED, the value, and the text on the display of the unit |

## Remotes and sensors

`hru300/remotes` has an object for each device. The add-on reads the list every 5 minutes, but a new demand, CO₂ value, or command arrives within seconds.

| Key | Values |
|---|---|
| `node` | the number of the device in the unit |
| `type` | `co2_sensor`, `rft` for a remote with only buttons, or `null` for a device that the add-on doesn't recognize |
| `name` | the model, such as `VMS-12C39`, or empty |
| `rf_id` | the ID of the device in radio messages, such as `12:34:56` |
| `version` | the firmware version of the device, or 0 |
| `last_heard` | seconds since the last message, or `null` if the unit has heard nothing since it got power |
| `signal` | signal strength in dBm |
| `co2` | ppm |
| `demand` | 0 to 100 % |
| `last_command` | the code of the last command from the remote |

The codes for `last_command` are 1 for low, 2 for medium, 3 for high, 13 for a timer, 24 for auto, and 25 for auto-night. The auto button of an RFT Auto gives 2. For the mode of the zone now, see [Zone](#zone), because the mode can also change without the remote.

ithowifi can leave entries of its own remotes in this list. They have IDs close to the end of the MAC address of the add-on.

## Zone

| Key | Values |
|---|---|
| `mode` | `low`, `medium`, `high`, `auto`, `auto_night`, or `timer` |
| `demand` | 0 to 100 % |
| `timer` | minutes left, 0 without a timer |
| `co2` | ppm |
| `valve_open` | 0 to 100 %. Only a patched version of the fan's firmware reports it. |
| `source` | what made the last change of the mode, the demand, or the timer: `addon`, `remote`, or `null` before the first change |
| `via` | how the last change by the add-on came in: `mqtt`, or `web` for the add-on's page |
| `confirmed` | `false` when the unit hasn't confirmed a change by the add-on |

`source` is also `remote` when the unit made the change, for example at the end of a timer. A command with the mode or demand that the zone already has isn't a change. `via` is `null` when the add-on made the change by itself, or when `source` isn't `addon`.

The `set` topic of a zone takes a JSON object with one or more of these keys:

| Key | Values |
|---|---|
| `mode` | For a zone: `low`, `medium`, `high`, `auto`, or `auto_night`. For the house: `low`, `medium`, `high`, or `auto`. |
| `demand` | 0 to 100 %, or `null` to end the demand of the add-on. The fan uses it in auto and auto-night only. |
| `timer` | 10, 20, or 30 minutes. It can't go together with another key. |

## Overrides

`hru300/overrides` has these keys. Each override is `null` when it is off, and an object with its `value` when it is on. `hold_time` is the number of seconds left. The add-on reads it every 30 seconds, and it has no meaning while every override is off.

| Key | Range |
|---|---|
| `extract_temperature` | -20 to 70 °C |
| `outside_temperature` | -20 to 70 °C. This is the separate outside sensor. |
| `supply_temperature` | -20 to 70 °C |
| `intake_temperature` | -20 to 70 °C. This is the outside air that enters the unit. |
| `supply_probe_heated` | -20 to 70 °C |
| `exhaust_temperature` | -20 to 70 °C |
| `extract_probe_heated` | -20 to 70 °C |
| `fan_speed` | 300 rpm to the `high_speed_max` setting |
| `frost_valve_open`, `bypass_open`, `sleeping_valve_open`, `living_valve_open` | 0 to 100 % |

`hru300/overrides/set` takes a JSON object with the same keys. A number sets an override, and `null` releases it. One message can't do both. `hold_time` is optional, 60 to 3600 seconds, and 600 by default. The plain text `release` releases all overrides.

## Result

| Key | Values |
|---|---|
| `command` | `overrides`, `zone/house`, `zone/living`, `zone/sleeping`, `filter`, `faults`, or `settings` |
| `payload` | the message that the add-on received, or empty if it was too long |
| `outcome` | `done` when the unit confirmed it, `sent` when the unit can't confirm it, for example a demand, `refused` when the add-on didn't send it, or `not_confirmed` |
| `reason` | a text for people, or `null` |

## Fault

`fault` in `hru300/status` is a number. The display shows it as a letter and a number.

| Number | Display | Meaning |
|---|---|---|
| 0 | | no fault |
| 1 | `W01` | The filter needs cleaning. |
| 2 | `W02` | The filter needs replacing. |
| 51 | `B01` | fault of the outside temperature sensor |
| 52 | `B02` | Fault of the sensor for the outside air that enters the unit. The unit goes into frost protection. |
| 53 | `B03` | fault of the exhaust temperature sensor |
| 54 | `B04` | fault of the extract temperature sensor |
| 55 | `B05` | fault of the supply temperature sensor |
| 56 | `B06` | The frost valve doesn't move. |
| 57 | `B07` | The bypass valve doesn't move. |
| 58 | `B08` | The zone valve of the sleeping zone doesn't move. |
| 59 | `B09` | The zone valve of the living zone doesn't move. |
| 101 | `E01` | fault of the fan |

The unit reports only the most serious one, so a fault hides a filter warning.

The meanings come from chapter 7 of Itho Daalderop's installation manual for the HRU ECO 300 with Duo Zone, 01-03009-006.
