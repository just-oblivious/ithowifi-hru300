# MQTT topics

`hru300` is the base topic. You can change it on the add-on's page.

The add-on retains every message except those on `hru300/result`, so a new subscriber gets the latest values at once. It publishes a topic when a value in it changes, with at least one second between two messages.

| Topic | Content |
|---|---|
| `hru300/availability` | `online` or `offline`. It is `offline` when the add-on isn't connected, or when the fan hasn't reported its status for a minute. |
| `hru300/device` | the type and the versions of the unit, whether the add-on supports it (`supported`), whether it was tested with this version of the fan's firmware (`tested`), whether the unit has Duo Zone (`duo_zone`), and whether the RF Bridge answers (`bridge_answers`). If it doesn't, the zones and the remotes can be old. |
| `hru300/status` | temperatures, flows, fan speed, valves, faults, counters, and the content of the display |
| `hru300/zone/house` | mode, demand, and timer of the whole house |
| `hru300/zone/living`, `hru300/zone/sleeping` | the same for a zone, with its CO₂ level and the position of its valve, only with Duo Zone |
| `hru300/overrides` | the time left, and the value of each override, or `null` when it is off |
| `hru300/remotes` | a list of the remotes and sensors that the unit knows, updated every 5 minutes |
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

Each takes a message of at most 512 bytes. The add-on refuses a retained command, because it can't tell how old it is.

Every message from the add-on except `availability` is a JSON object, and `remotes` is a JSON list. A value that the unit doesn't have is `null`.

## Remotes and sensors

`hru300/remotes` has an object for each device:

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
| `last_command` | the code of the last command from the remote: 1 for low, 2 for medium, 3 for high, 13 for a timer, 24 for auto, and 25 for auto-night. The auto button of an RFT Auto gives 2. This isn't the mode of the zone now, because the mode can also change without the remote. For that, see [Zone](#zone). |

ithowifi can leave entries of its own remotes in this list. They have IDs close to the end of the MAC address of the add-on.

## Zone

| Key | Values |
|---|---|
| `mode` | `low`, `medium`, `high`, `auto`, `auto_night`, or `timer` |
| `demand` | 0 to 100 % |
| `timer` | minutes left, 0 without a timer |
| `co2` | ppm |
| `valve_open` | 0 to 100 %. Only a patched version of the fan's firmware reports it. |
| `source` | `addon` when the add-on made the last change of the mode, the demand, or the timer. `remote` when a remote made it, or when the unit did, for example at the end of a timer. A command with the mode or demand that the zone already has isn't a change. |
| `via` | How the last change by the add-on came in: `mqtt`, or `web` for the add-on's page. `null` when the add-on made it by itself, or when `source` isn't `addon`. |
| `confirmed` | `false` when the unit hasn't confirmed a change by the add-on |

The `set` topic of a zone takes a JSON object with one or more of these keys:

| Key | Values |
|---|---|
| `mode` | For a zone: `low`, `medium`, `high`, `auto`, or `auto_night`. For the house: `low`, `medium`, `high`, or `auto`. |
| `demand` | 0 to 100 %, or `null` to end the demand of the add-on. The fan uses it in auto and auto-night only. |
| `timer` | 10, 20, or 30 minutes. It can't go together with another key. |

## Overrides

`hru300/overrides` has these keys. Each override is `null` when it is off, and an object with its `value` when it is on. `hold_time` is the number of seconds left.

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
| 3 | `W03` | unknown warning |
| 51 | `B01` | fault of the outside sensor |
| 52 | `B02` | Fault of the sensor for the outside air that enters the unit. The unit goes into frost protection. |
| 53 | `B03` | fault of the exhaust sensor |
| 54 | `B04` | fault of the extract sensor |
| 55 | `B05` | fault of the supply sensor |
| 56 to 59 | `B06` to `B09` | fault of a valve |
| 101 | `E01` | fault of the fan |

The unit reports only the most serious one, so a fault hides a filter warning.
