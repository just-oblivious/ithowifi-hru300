# Move Home Assistant from ithowifi

This firmware has its own MQTT topics and entities. Entities, dashboards, and automations that you made with ithowifi don't work with it, so you have to move them. This guide covers all three ways to connect ithowifi to Home Assistant:

- **IthoWiFi**, the integration of NRG.Watch
- **haithowifi**, the integration that shows up as "Itho WiFi Add-on"
- **MQTT discovery** by ithowifi itself, or MQTT entities that you wrote in YAML

Until you have finished, your automations don't control the ventilation. The unit then keeps working by itself, with its own sensors and remotes.

## Before you install the firmware

1. Check that you don't need a function that has no replacement. This firmware has no REST API, no fan entity, and no support for Homey or Domoticz. It doesn't use the radio module, and it has no CO₂ or humidity control of its own.
2. If you use the IthoWiFi integration and have no MQTT broker, install one, and set up the MQTT integration of Home Assistant.
3. Write down the entity IDs of ithowifi that your dashboards and automations use. To find out where Home Assistant uses an entity, open it and look at **Related**.
4. Switch off the automations that send commands to ithowifi.

## Connect the new firmware

1. [Install the firmware](install-and-go-back.md#install), and click **Keep this firmware**.
2. [Connect it to MQTT](mqtt.md). You can use the broker and the login that ithowifi used. If your broker limits the topics of that user, allow `hru300/#` and `homeassistant/#`.
3. In Home Assistant, open the device **HRU 300** and compare its values with the display of the unit.

## Remove the old entities

Don't trust the old entities from here on. ithowifi can disappear without telling the broker, and Home Assistant then keeps showing the last values as if they were current.

Remove them before you change the entity IDs of the new ones, because two entities can't have the same ID. Home Assistant keeps the history of the old entities for now.

**If you use an integration:**

1. Open **Settings > Devices & services**, and select **IthoWiFi** or **Itho WiFi Add-on**.
2. Open the menu of the entry of this unit, and click **Delete**. Leave the entries of other Itho devices.

The HRU card of the IthoWiFi integration doesn't work with the new entities, so remove it from your dashboards. For a unit with Duo Zone, you can [add the card of this project](home-assistant.md#add-the-dashboard-card) instead.

**If you use MQTT discovery**, clear ithowifi's discovery message. Open **Developer tools > Actions**, switch to YAML mode, and run this action. Replace `nrg-itho-1a2b` with the host name of your add-on in ithowifi.

```yaml
action: mqtt.publish
data:
  topic: homeassistant/device/nrg-itho-1a2b/config
  payload: ""
  retain: true
```

**If you wrote the entities in YAML**, you can [change them to the new topics](#change-your-own-mqtt-entities) and keep them. Otherwise, remove them from the YAML, reload it, and delete the entities that are left under **Settings > Devices & services > Entities**.

With haithowifi, MQTT discovery, or your own entities, the broker can also keep ithowifi's message that it is online. Clear it with the same action and the topic `itho/lwt`. If you had another base topic, use that instead of `itho`. The default of haithowifi is `ithohru`.

## Keep the history of a sensor

A new entity can continue the history and the long-term statistics of an old one. Your dashboards then also keep working.

1. Look up the new entity in [Sensors](#sensors).
2. Check that the old one is gone, and that both have the same unit.
3. Open the new entity, open its settings, and replace the entity ID with the old one.

Do this soon. The values that the new entity recorded before the change stay under its first ID.

Don't do this for these entities, because their values have another meaning now:

- **The bypass.** ithowifi's value is 100 % when the bypass is closed. Here, 0 % is closed and 100 % is open.
- **The frost valve.** ithowifi gives steps, and this firmware gives a percentage.
- **The status and the error number.** Both are texts now.

## Change dashboards and automations

1. Replace the old entity IDs that you didn't keep. [Sensors](#sensors) and [Controls](#controls) list the new ones.
2. If a condition compares the bypass, turn the comparison around.
3. If a condition compares the status or the error number, use the [new texts](#status-and-error-number).
4. If a template looks for a value such as -327.67 to detect a broken sensor, look for `unknown` instead.
5. Replace the actions of the old fan entity.
6. Switch the automations on again, one at a time. Check on the add-on's page that each one does what you expect.

This action, for example, set the mode with ithowifi:

```yaml
action: fan.set_preset_mode
target:
  entity_id: fan.itho_non_cve_fan
data:
  preset_mode: High
```

This one does the same for the whole house:

```yaml
action: select.select_option
target:
  entity_id: select.hru_300_house_mode
data:
  option: high
```

You can now also control the living zone and the sleeping zone separately, and see whether the unit has taken over a mode. [Set the mode, the demand, or a timer](zones.md) explains how the zones affect each other.

If an automation sends a demand, set a limit, so that an old demand doesn't stay when Home Assistant stops. See [How long a demand lasts](zones.md#how-long-a-demand-lasts).

## Change your own MQTT entities

You can keep entities that you wrote in YAML. Keep the `unique_id` of each one, so that Home Assistant keeps its ID and history. To avoid a second set of entities, clear **Home Assistant discovery prefix** on the add-on's **MQTT** page.

1. Replace the topic and the key in the template. [MQTT topics](mqtt-topics.md) lists them.
2. Replace the topic for the availability with `hru300/availability`.
3. Remove `expire_after`. The add-on only sends a message when a value changes, so a value that stays the same would expire.
4. Send commands to the new topics, without the retain flag. The add-on refuses a retained command.
5. If you read the response to a command, use `hru300/result`.

A sensor for the fan speed then looks like this:

```yaml
mqtt:
  sensor:
    - name: Fan speed
      unique_id: my_old_unique_id
      state_topic: hru300/status
      value_template: "{{ value_json.fan_speed }}"
      unit_of_measurement: rpm
      state_class: measurement
      availability_topic: hru300/availability
```

## Which entity replaces which

The entity IDs are those that Home Assistant gives by itself. Entities marked with * are hidden at first. Open the device, select the entity, and enable it.

### Sensors

The first column has the names that ithowifi uses. The IthoWiFi integration and haithowifi can show a shorter or translated name.

| ithowifi | New entity |
|---|---|
| RPM of the motor | `sensor.hru_300_fan_speed` |
| Absolute speed of the fan | `sensor.hru_300_absolute_fan_speed` |
| Relative fanspeed | `sensor.hru_300_relative_fan_speed` |
| Status | `sensor.hru_300_operating_mode` |
| Error number | `sensor.hru_300_fault_code` |
| Measured temperature of mixed outside air | `sensor.hru_300_outside_air_temperature` |
| Measured outside temperature | `sensor.hru_300_outside_sensor_temperature` |
| Inlet temperature | `sensor.hru_300_supply_temperature` |
| Temperature of the extracted air | `sensor.hru_300_extract_temperature` |
| Temperature of the blown out air of the house | `sensor.hru_300_exhaust_temperature` |
| The desired inlet temperature | `sensor.hru_300_supply_temperature_setpoint` |
| The flow of the inflated air | `sensor.hru_300_supply_flow` |
| The flow of the blown air | `sensor.hru_300_extract_flow` |
| The mass flow of the air entering the house | `sensor.hru_300_supply_mass_flow` * |
| The mass flow of the air leaving the house | `sensor.hru_300_extract_mass_flow` * |
| Desired capacity | `sensor.hru_300_flow_setpoint` * |
| Percentage that the bypass valve is open | `sensor.hru_300_bypass` |
| Number of steps the frost valve is open | `sensor.hru_300_frost_valve` |
| Highest measured CO2 | `sensor.hru_300_highest_co2` |
| Highest measured RH | `sensor.hru_300_highest_humidity`, only with a humidity sensor |
| Number of hours of too cold air | `sensor.hru_300_frost_duration` |
| Temporary speed reduction | `sensor.hru_300_frost_speed_reduction` |
| Sample timer in frost mode | `sensor.hru_300_frost_sample_timer` * |
| Hysteresis of the frost | `sensor.hru_300_frost_hysteresis` * |
| Hysteresis use in control mode | `sensor.hru_300_control_hysteresis` * |
| Timer for how long the house is cooled | `sensor.hru_300_cooling_timer` * |
| Timer for how long the house is heated | `sensor.hru_300_heating_timer` * |
| Measured waste temperature heated NTC | `sensor.hru_300_extract_flow_probe_heated_sensor` * |
| Measured blend temperature heated NTC | `sensor.hru_300_supply_flow_probe_heated_sensor` * |
| Busy doing adjustments | `binary_sensor.hru_300_busy_adjusting` * |
| Current consumption of fan, and the desired one | none |

The CO₂ value of a zone is in `sensor.hru_300_living_zone_co2` and `sensor.hru_300_sleeping_zone_co2`. Each CO₂ sensor also is a device of its own.

### Controls

ithowifi sends these commands as a remote. If you joined that remote to one zone, use the entities of that zone instead of those of the house.

| ithowifi | New entity | Option |
|---|---|---|
| Low | `select.hru_300_house_mode` | `low` |
| High | `select.hru_300_house_mode` | `high` |
| Auto | `select.hru_300_house_mode` | `auto` |
| Medium | `select.hru_300_house_mode` | `medium` |
| Auto (night) | `select.hru_300_living_zone_mode`, the sleeping zone follows | `auto_night` |
| Timer 10, 20, or 30 | `button.hru_300_house_timer_10_min` *, and the same for 20 and 30 | |

### Status and error number

ithowifi gives the status as a number. Only haithowifi turns it into a text.

| Number | haithowifi | `sensor.hru_300_operating_mode` |
|---|---|---|
| 4 | Heat Recovery | `heat_recovery` |
| 5 | Heat Recovery | `heat_recovery_balanced` |
| 6 | Heat Recovery (Frost) | `frost_protection` |
| 7 | Unknown status | `frost_protection_reduced` |
| 8 | Cooling Recovery | `cold_recovery` |
| 9 | Summer Bypass | `summer_bypass` |

`sensor.hru_300_fault_code` has the text of the display, such as `B02` instead of 52, and `none` without a fault. [Fault](mqtt-topics.md#fault) lists the numbers and the texts. The binary sensors **Fault** and **Filter warning** are easier to use in an automation.

## If you go back to ithowifi

1. On the add-on's **MQTT** page, clear **Broker** and click **Store**. The new entities then disappear from Home Assistant.
2. [Go back to ithowifi](install-and-go-back.md#go-back-to-ithowifi). It still has its own settings.
3. Set up the integration again, or restart ithowifi if you used MQTT discovery.
4. If an old entity comes back with another ID, change it to the ID that it had before.
