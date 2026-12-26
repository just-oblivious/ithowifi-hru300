# Use the unit in Home Assistant

This guide adds a drawing of the unit to a dashboard, and gives ideas for automations. First [connect the add-on to MQTT and Home Assistant](mqtt.md).

The examples use the entity IDs that Home Assistant gives by itself. If you changed yours, change them in the examples too. To find an entity ID, open **Settings > Devices & services > MQTT**, and then the device **HRU 300**.

## Add the dashboard card

The card draws the air through the unit with its live values. It only reads entities, and it sends nothing to the unit.

![The card in a dark theme: outside air and extract air cross in the heat exchanger, and the supply air goes to the living zone and the sleeping zone](../images/home-assistant-card.png)

It shows:

- the temperatures of the four air flows, which also set the colors of the ducts
- the operating mode, the fan speed, and a fault
- the positions of the bypass and the frost valve
- the filter warning, or the days until the next one, and the run time
- the CO₂ of the living zone and the sleeping zone

The card is for a unit with Duo Zone. It doesn't draw the valves of the zones, because the firmware of the fan doesn't report their positions.

### Install the card

1. Copy [`home-assistant/hru300-card.js`](../../home-assistant/hru300-card.js) from this repository to the folder `www` next to your `configuration.yaml`. If you had to create that folder, restart Home Assistant.
2. Open **Settings > Dashboards**. In the menu at the top right, choose **Resources**, and then **Add resource**. If an older version of Home Assistant doesn't show **Resources**, switch on **Advanced mode** in your user profile first.
3. Enter `/local/hru300-card.js?v=1`, choose **JavaScript module**, and click **Create**.
4. Reload the page in your browser.
5. Edit a dashboard, click **Add card**, and choose **HRU ECO 300**. You can also add a **Manual** card with this text:

```yaml
type: custom:hru300-card
```

Click a part of the drawing to open its entity.

### Use other entities

If an entity has another ID, for example because you [kept the history of an old sensor](move-home-assistant.md#keep-the-history-of-a-sensor), set it under `entities`. The same works for a zone without a CO₂ sensor of the unit. Choose any other CO₂ sensor in that zone:

```yaml
type: custom:hru300-card
entities:
  outside: sensor.itho_non_cve_mixed_outside_air_temp
  co2_sleeping: sensor.bedroom_co2
```

| Key | Default |
|---|---|
| `mode` | `sensor.hru_300_operating_mode` |
| `fault` | `sensor.hru_300_fault_code` |
| `speed` | `sensor.hru_300_absolute_fan_speed` |
| `rpm` | `sensor.hru_300_fan_speed` |
| `outside` | `sensor.hru_300_outside_air_temperature` |
| `supply` | `sensor.hru_300_supply_temperature` |
| `extract` | `sensor.hru_300_extract_temperature` |
| `exhaust` | `sensor.hru_300_exhaust_temperature` |
| `bypass` | `sensor.hru_300_bypass` |
| `frost` | `sensor.hru_300_frost_valve` |
| `filter_days` | `sensor.hru_300_filter_days` |
| `filter_cleanings` | `sensor.hru_300_filter_cleanings` |
| `runtime` | `sensor.hru_300_run_time` |
| `co2_living` | `sensor.hru_300_living_zone_co2` |
| `co2_sleeping` | `sensor.hru_300_sleeping_zone_co2` |

The outside air is the temperature that the unit works with. While you [override that sensor](overrides.md), the card shows the value of the override.

### Change or update the card

All texts are in `LABELS` and `MODES` at the top of the file, so you can translate them there. After each change or update of the file, raise the number after `?v=` in the resource. Otherwise, browsers keep using the old file.

### If the card doesn't work

| What you see | What to do |
|---|---|
| "Custom element doesn't exist: hru300-card" | Check the resource, and reload the page without its cache. |
| "Unit unavailable" and a dash for every value | Check the entity IDs, and the [connection of the add-on](mqtt.md#if-it-doesnt-connect). |
| A dash for one temperature | That sensor of the unit gives no value. It can be broken. |
| No CO₂ under a zone | The unit has no CO₂ sensor in that zone. [Use another one](#use-other-entities). |

## Automate the ventilation

The unit already controls the air in a zone that has one of its own CO₂ sensors. Automations are useful for what the unit can't see, such as other sensors in your house, or whether anyone is at home.

To use an example, open **Settings > Automations & scenes**, create an automation, and choose **Edit in YAML** in its menu. Replace the text with the example, and change the entities of the sensors to your own.

### Choose between a demand, a mode, and a timer

| Control | Use it for |
|---|---|
| Demand, 0 to 100 % | Air that follows a sensor. It counts only in auto and auto-night, so a mode that someone chooses on a remote still wins. |
| Mode | A situation that lasts, such as an empty house. |
| Timer | Extra air for 10, 20, or 30 minutes. The unit ends it by itself. |

Without a limit, the unit keeps the last demand when Home Assistant stops. The examples send their demand every 5 minutes, so set the [limit for a demand](zones.md#how-long-a-demand-lasts) to 15 minutes. Do this before you switch the first one on.

If two automations control the same zone, the last one wins. Use one automation for each zone, and let it choose the highest demand.

### Give a zone more air when the CO₂ rises

Use this for rooms without a CO₂ sensor of the unit. The example takes the highest value of two sensors in the sleeping zone. The demand is 0 % up to 700 ppm, 50 % at 950 ppm, and 100 % from 1200 ppm.

```yaml
alias: Sleeping zone follows the CO₂
triggers:
  - trigger: time_pattern
    minutes: "/5"
variables:
  levels: >
    {{ ['sensor.bedroom_co2', 'sensor.office_co2']
      | map('states') | select('is_number') | map('float') | list }}
conditions: "{{ levels | count > 0 }}"
actions:
  - action: number.set_value
    target:
      entity_id: number.hru_300_sleeping_zone_demand
    data:
      value: "{{ [0, [100, (levels | max - 700) / 5] | min] | max | round }}"
```

The conversion is `(CO₂ - 700) / 5`. To start later, raise 700. To react more strongly, lower 5.

If none of the sensors works, the automation sends nothing, and the limit ends the demand. If the zone also has a CO₂ sensor of the unit, that sensor and the automation replace each other's demand. Add `sensor.hru_300_sleeping_zone_co2` to the list then, so that the automation takes it into account.

### Extract more air when the bathroom is humid

A bathroom has an extract point, so use the demand of the house. The demand is 0 % up to 65 % humidity, and 100 % from 85 %.

```yaml
alias: House follows the humidity in the bathroom
triggers:
  - trigger: time_pattern
    minutes: "/5"
  - trigger: numeric_state
    entity_id: sensor.bathroom_humidity
    above: 75
conditions: "{{ states('sensor.bathroom_humidity') | is_number }}"
actions:
  - action: number.set_value
    target:
      entity_id: number.hru_300_house_demand
    data:
      value: "{{ [0, [100, (states('sensor.bathroom_humidity') | float - 65) * 5] | min] | max | round }}"
```

The second trigger starts the ventilation at once when someone takes a shower.

The unit moves the larger of two air flows: that of the house, or that of both zones together. The fan therefore speeds up only if the zones ask for less air than the house does.

In a humid summer, the bathroom can stay above 65 % all day. Raise 65 then, or subtract the humidity of another room and use a smaller number instead of 65.

### Ventilate less while nobody is home

This example sets both zones to low when the last person has been away for 10 minutes, and to auto when someone comes home. It needs a person in Home Assistant with a phone or another device tracker for everyone in your house.

```yaml
alias: Low ventilation while nobody is home
triggers:
  - trigger: numeric_state
    entity_id: zone.home
    below: 1
    for: "00:10:00"
    id: low
  - trigger: numeric_state
    entity_id: zone.home
    above: 0
    id: auto
actions:
  - action: select.select_option
    target:
      entity_id:
        - select.hru_300_living_zone_mode
        - select.hru_300_sleeping_zone_mode
    data:
      option: "{{ trigger.id }}"
```

In low, a zone ignores its CO₂ sensor. Don't use this example if visitors or pets often stay at home without you.

### Get a message about a fault or the filter

```yaml
alias: Tell me about the ventilation unit
triggers:
  - trigger: state
    entity_id: sensor.hru_300_fault_code
    not_from:
      - unknown
      - unavailable
    not_to:
      - none
      - unknown
      - unavailable
actions:
  - action: persistent_notification.create
    data:
      title: Ventilation unit
      message: "The unit reports {{ trigger.to_state.state }}."
```

The message appears under **Notifications** in Home Assistant. To get it on your phone, replace the action with the one of the Home Assistant app, such as `notify.mobile_app_my_phone`. [Fault](mqtt-topics.md#fault) explains the codes.

### More ideas

- **Cooking.** Press **House timer 30 min** when the cooker hood goes on. Home Assistant hides this button at first, so enable it.
- **Night.** Set a zone to `auto_night` when you go to bed, and to `auto` in the morning. The other zone follows both times. This needs a CO₂ sensor of the unit.
- **Smoke or fine dust outside.** Set both zones to `low` while an outdoor sensor measures a high value, and to `auto` when the air is clean again.
- **Open windows.** Set a zone to `low` while its windows are open.
- **Summer nights.** Open the bypass when the house is warm and the outside air is cooler. [Operate the bypass by hand](overrides.md#operate-the-bypass-by-hand) explains how, and what to watch out for.
