# Change a setting of the unit

The unit keeps its settings after a power cut. Write down the old value before you change one.

**Warning:** The unit accepts almost any value, also one that doesn't suit your house. If you raise the frost protection times or lower the frost protection temperature, the heat exchanger can freeze. An installer has set the flows under "Commissioning" for your ducts.

First [connect the add-on to MQTT and allow overrides and settings](mqtt.md#allow-overrides-and-settings).

## Use Home Assistant

**Desired indoor temperature** is on the page of the device **HRU 300**. Home Assistant hides the other settings at first. To change one of those:

1. Open the device, select the setting, and enable it.
2. Enter a value. Home Assistant shows the range that the unit reports.

## Use MQTT

Send one setting in each message to `hru300/settings/set`:

| Message | Effect |
|---|---|
| `{"desired_temperature": 21.5}` | sets the desired indoor temperature to 21.5 °C |
| `{"night_boost": 0}` | switches the summer night boost off |

The outcome arrives on `hru300/result`. The add-on reads the setting back, so `done` means that the unit has stored the value. If a value is outside the range or between two steps, the outcome is `refused` and `reason` tells the range.

[Settings of the unit](settings-list.md) lists all settings, their keys, and what they influence. The add-on's page shows the same list with the current values, under **Settings**.

## Changes on the display

If you change the desired temperature or a fan speed in the menu of the unit's display, the add-on shows the new value within a few seconds. It reads all other settings once an hour.
