# Override a sensor or a valve

An override replaces the value of a sensor, or sets the fan speed or a valve. The fan ends all overrides after their hold time, which is 10 minutes unless you choose another one. To keep an override on, send it again before that.

**Warning:** The unit bases its control on these values, so a wrong one can damage it or upset the ventilation of your house. For example, the unit uses the outside air temperature for its frost protection. If you override it with a temperature that is too warm, or hold the frost valve closed in frost, the heat exchanger can freeze.

While an override is on, the main screen of the add-on's page shows the time left under **Overrides**. **End all overrides** ends them at once.

First [connect the add-on to MQTT and allow overrides and settings](mqtt.md#allow-overrides-and-settings).

## When to use an override

Overrides are useful in two situations:

- A sensor of the unit is broken, and you want to [keep the unit running](#keep-the-unit-running-with-a-broken-sensor) until you can repair it.
- You want to [operate the bypass by hand](#operate-the-bypass-by-hand), for example to cool the house when the unit doesn't do so by itself.

To get more or less air, [set a mode or a demand](zones.md) instead of overriding the fan speed or the valves of the zones. The unit then keeps control of its air flows. If the fan has another firmware version than 10, you can't override the fan speed.

## Use Home Assistant

The device **HRU 300** gets a number for each override. Home Assistant hides them at first.

1. Open the device, select the number that you need, and enable it.
2. Enter a value. The number shows it as soon as the fan has confirmed it.

The number is "unknown" while the override is off. **Override time left** shows the seconds until all overrides end. **Release overrides** ends them at once.

A value that you enter this way ends after 10 minutes. The two sections below have automations that keep an override on. To use one, open **Settings > Automations & scenes**, create an automation, choose **Edit in YAML** in its menu, and replace the text with the example.

## Keep the unit running with a broken sensor

The unit can't work normally without some of its sensors. If the sensor for the outside air breaks, the unit sees extreme cold. It shows `B02`, goes into frost protection, and doesn't cool the house in summer. After about 24 hours, it slows the fan down to its lowest speed.

An override with the temperature from another sensor brings the unit back to normal. On a real unit, the fan used the new value after about 6 seconds, `B02` went away, and heat recovery started. When the override ends, the fault comes back.

| Broken sensor | Override | What the unit uses it for | Where to measure instead |
|---|---|---|---|
| Outside air that enters the unit, `B02` | `intake_temperature` | frost protection, and the choice between heat recovery and cooling | outside in the shade, or in the duct that brings in the outside air |
| Extract air, `B04` | `extract_temperature` | the choice between heat recovery and cooling | in the extract duct, or in a room that represents the house |
| Supply air, `B05` | `supply_temperature` | the position of the bypass | in the supply duct, after the unit |
| Outside sensor, `B01` | `outside_temperature` | little, so an override is rarely needed | outside in the shade |

Only the override of the outside air that enters the unit was tested on a real unit. The others were tested only in simulation.

A broken sensor doesn't always cause a fault. In simulation, the supply temperature stayed at exactly 22 °C with a broken wire. The temperature of the outside sensor stayed at exactly 10 °C, and it does the same on a real unit.

**Warning:** Always send a temperature that you measure. With a fixed mild value, such as 10 °C, the unit never protects its heat exchanger against frost.

This automation replaces the broken sensor for the outside air. Change `sensor.outside_temperature`, in three places, to your own sensor:

```yaml
alias: Send the outside temperature to the ventilation unit
triggers:
  - trigger: time_pattern
    minutes: "/2"
conditions:
  - condition: numeric_state
    entity_id: sensor.outside_temperature
    above: -19
    below: 50
  - condition: template
    value_template: "{{ now() - states.sensor.outside_temperature.last_reported < timedelta(hours=1) }}"
actions:
  - action: mqtt.publish
    data:
      topic: hru300/overrides/set
      payload: "{{ {'intake_temperature': (states('sensor.outside_temperature') | float - 1) | round(1)} | tojson }}"
```

- The automation sends a temperature that is 1 °C lower than the measured one. Frost protection then starts a little early instead of too late.
- If your sensor stops reporting, the conditions are false. The override ends within 10 minutes, and the unit goes back to frost protection. The same happens if Home Assistant stops.
- Some sensors report only when the temperature changes. If the override ends in steady weather, raise the hour in the second condition.

The override is a workaround, so plan the repair. The broken sensor for the outside air is also part of the probe that measures the supply flow. **Supply flow** can therefore stay wrong while the override is on. After the repair, switch the automation off and press **Release overrides**.

## Operate the bypass by hand

The bypass leads the extract air around the heat exchanger. At 0 %, all extract air goes through the exchanger and warms or cools the supply air. At 100 %, all of it goes around, and the supply air is about as warm as the outside air.

Normally, the unit moves the bypass itself. You can do it by hand in these cases:

- **Cool the house on a summer night.** The unit cools only when the house is warmer than the desired indoor temperature and the outside air isn't colder than **Minimum outside temperature for cooling**. It also waits a number of hours first. Open the bypass if you don't want to wait for that.
- **Keep the warmth inside.** On a sunny day in spring, the unit can start to cool while you want to save the warmth for the night. Close the bypass to keep heat recovery on.
- **Check the bypass.** The unit counts the steps of the motor and doesn't measure where the valve is, so a stuck bypass still seems to move. Open the bypass and watch **Supply temperature**. It has to move toward **Outside air temperature**.

If you want another behavior every day, change the [settings for the temperature and the bypass](settings-list.md#temperature-and-bypass) instead. The unit keeps those without Home Assistant.

**Warning:** Don't open the bypass in cold weather. The supply air then comes into your rooms at the outside temperature, and moisture can condense on the cold ducts. The unit doesn't stop you.

To open or close the bypass once, enable the number **Override bypass** and enter 100 or 0. To keep it in a position, use a switch and a slider:

1. Enable the number **Override bypass** of the device **HRU 300**. The automation uses it to see whether the override is on.
2. Open **Settings > Devices & services > Helpers**, and create a **Toggle** with the name `Bypass by hand`.
3. Create a **Number** helper with the name `Bypass position`, from 0 to 100 in steps of 5.
4. Create this automation:

```yaml
alias: Operate the bypass by hand
triggers:
  - trigger: state
    entity_id:
      - input_boolean.bypass_by_hand
      - input_number.bypass_position
  - trigger: time_pattern
    minutes: "/2"
actions:
  - choose:
      - conditions: "{{ is_state('input_boolean.bypass_by_hand', 'on') }}"
        sequence:
          - action: number.set_value
            target:
              entity_id: number.hru_300_override_bypass
            data:
              value: "{{ states('input_number.bypass_position') | int }}"
      - conditions: "{{ states('number.hru_300_override_bypass') | is_number }}"
        sequence:
          - action: mqtt.publish
            data:
              topic: hru300/overrides/set
              payload: '{"bypass_open": null}'
```

Switch the toggle off to give the bypass back to the unit. The automation then releases only the bypass, so an override of a sensor stays on.

If Home Assistant stops, the bypass goes back to the unit when the hold time ends. All overrides share that hold time. If you also send a temperature every few minutes, the bypass therefore stays where it is until you release it.

With this firmware, the override of the bypass was tested only in simulation.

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
