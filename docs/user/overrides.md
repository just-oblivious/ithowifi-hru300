# Override a sensor or a valve

An override replaces the value of a sensor, or sets the fan speed or a valve. The fan ends all overrides after their hold time, which is 10 minutes unless you choose another one. To keep an override on, send it again before that.

**Warning:** The unit bases its control on these values, so a wrong one can damage it or upset the ventilation of your house. For example, the unit uses the outside air temperature for its frost protection. If you override it with a temperature that is too warm, or hold the frost valve closed in frost, the heat exchanger can freeze.

While an override is on, the main screen of the add-on's page shows the time left under **Overrides**.

First [connect the add-on to MQTT and allow overrides and settings](mqtt.md#allow-overrides-and-settings).

If the fan has another firmware version than 10, you can't override the fan speed.

## Use Home Assistant

The device **HRU 300** gets a number for each override. Home Assistant hides them at first.

1. Open the device, select the number that you need, and enable it.
2. Enter a value. The number shows it as soon as the fan has confirmed it.

The number is "unknown" while the override is off. **Override time left** shows the seconds until all overrides end. **Release overrides** ends them at once.

To keep an override on, send it from an automation every few minutes. This example replaces a broken outside air sensor:

```yaml
triggers:
  - trigger: time_pattern
    minutes: "/2"
conditions:
  - condition: numeric_state
    entity_id: sensor.outside_temperature
    above: -20
    below: 50
actions:
  - action: mqtt.publish
    data:
      topic: hru300/overrides/set
      payload: "{{ {'intake_temperature': states('sensor.outside_temperature') | float} | tojson }}"
```

If the outside sensor stops reporting, the condition is false and the override ends by itself.

## Use MQTT

Send a JSON object to `hru300/overrides/set`:

| Message | Effect |
|---|---|
| `{"intake_temperature": 4.5}` | overrides the outside air temperature for 10 minutes |
| `{"bypass_open": 100, "hold_time": 1800}` | opens the bypass for 30 minutes |
| `{"bypass_open": null}` | releases the bypass |
| `release` | releases all overrides |

All overrides share one hold time, so each new command restarts it for all of them. [MQTT topics](mqtt-topics.md#overrides) lists the overrides and their ranges.

The outcome of the command arrives on `hru300/result`. If it is `refused` or `not_confirmed`, `reason` tells why. The fan moves its valves to their end stops after a start, so the add-on refuses an override of a valve for the first 90 seconds.
