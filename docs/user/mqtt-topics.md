# MQTT topics

`hru300` is the base topic. You can change it on the add-on's page.

The add-on retains every message, so a new subscriber gets the latest values at once. It publishes a topic when a value in it changes, with at least one second between two messages.

| Topic | Content |
|---|---|
| `hru300/availability` | `online` or `offline`. It is `offline` when the add-on isn't connected, or when the fan hasn't reported its status for a minute. |
| `hru300/device` | the type and the versions of the unit |
| `hru300/status` | temperatures, flows, fan speed, valves, faults, counters, and the content of the display |
| `hru300/zone/house` | mode, demand, and timer of the whole house |
| `hru300/zone/living`, `hru300/zone/sleeping` | the same for a zone, with its CO₂ level and the position of its valve |
| `hru300/overrides` | the time left, and the value of each override, or `null` when it is off |
| `hru300/remotes` | a list of the remotes and sensors that the unit knows, updated every 5 minutes |
| `hru300/settings` | the value and the range of each setting |

Every message except `availability` is a JSON object, and `remotes` is a JSON list. A value that the unit doesn't have is `null`.

## Zone

| Key | Values |
|---|---|
| `mode` | `low`, `medium`, `high`, `auto`, `auto_night`, or `timer` |
| `demand` | 0 to 100 % |
| `timer` | minutes left, 0 without a timer |
| `co2` | ppm |
| `valve_open` | 0 to 100 %. Only a patched version of the fan's firmware reports it. |
| `source` | `remote` when a remote made the last change, `addon` when the add-on did |
| `confirmed` | `false` when the unit hasn't confirmed a change by the add-on |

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
