# Change a setting of the unit

The unit keeps its settings after a power cut. Write down the old value before you change one.

**Warning:** The unit accepts almost any value, also one that damages it or doesn't suit your house. Only change a setting if you know what it does. For example, if you raise the frost protection times or lower the frost protection temperature, the heat exchanger can freeze. An installer has set the flows under "Commissioning" for your ducts.

## Use the add-on's page

1. Open the add-on's page, and then open **Settings**.
2. If the page says that changes of settings are off, click **Allow changes**, and confirm.
3. Enter a value, and click **Store** next to it.

If the fan has another firmware version than 10, the page leaves out many settings, because their numbers differ between versions.

The page shows the range that the unit reports and, where the name doesn't say enough, what the setting influences. **Store** disappears when the unit has confirmed the new value. [Settings of the unit](settings-list.md) has the same list.

## Use Home Assistant or MQTT

Only the desired indoor temperature is available there. First [connect the add-on to MQTT and allow overrides and settings](mqtt.md#allow-overrides-and-settings).

In Home Assistant, it is **Desired indoor temperature** on the page of the device **HRU 300**.

Over MQTT, send `{"desired_temperature": 21.5}` to `hru300/settings/set`. The outcome arrives on `hru300/result`. The add-on reads the setting back, so `done` means that the unit has stored the value. If the value is outside the range or between two steps, or if you send another setting, the outcome is `refused` and `reason` tells why.

## Changes on the display

If you change the desired temperature or a fan speed in the menu of the unit's display, the add-on shows the new value within a few seconds. It reads all other settings once an hour. To read them all at once, open **Settings** on the add-on's page and click **Refresh**.
