# Connect the add-on to MQTT and Home Assistant

You need an MQTT broker in your network. For Home Assistant, set up its MQTT integration with the same broker first.

If Home Assistant already uses ithowifi, follow [Move Home Assistant from ithowifi](move-home-assistant.md).

1. Open the add-on's page, and then open **MQTT**.
2. Under **Broker**, enter the name or the address of the broker.
3. If the broker asks for a login, enter the username and the password. The connection isn't encrypted.
4. Click **Store**. The status changes to "connected" within a few seconds.

In Home Assistant, the unit appears as the device **HRU 300** under **Settings > Devices & services > MQTT**. Each remote and sensor that the unit has heard is a device of its own. The first start takes up to a minute, because the add-on first reads the whole unit.

Home Assistant hides the values that few people need. To see one, open the device, select the entity, and enable it.

You can now [add a drawing of the unit to a dashboard, and automate the ventilation](home-assistant.md). You can also [set the mode, the demand, or a timer](zones.md) and [reset the filter warning and the fault history](filter-and-faults.md).

## Allow overrides and settings

[Overrides](overrides.md) and [settings](settings.md) change how the unit works at a low level. The add-on refuses both until you allow them.

**Warning:** A wrong value can damage the unit, switch off its protections, such as the one against frost, or upset the ventilation of your house. Only allow them if you know what you are doing.

1. On the add-on's page, open **MQTT** or **Settings**.
2. Click **Allow overrides and settings**, and confirm.

The add-on remembers your choice after a restart. To refuse them again, click **Stop allowing overrides and settings**. Overrides that are on then end after their hold time. Settings that you changed keep their new value.

## If it doesn't connect

The status on the page tells what is wrong.

| Status | What to do |
|---|---|
| can't reach the broker | Check the address and the port. The add-on tries again every 15 seconds. |
| the broker refuses the username or the password | Enter both again. |
| the broker refuses the connection | Look in the log of the broker. |
| lost the connection to the broker | Wait. The add-on tries again every 15 seconds. If this stays, check the broker and the WiFi. |

If Home Assistant shows the entities as unavailable, the add-on has lost the broker, or the fan hasn't answered for a minute.

## Change or remove the connection

If two add-ons use the same broker, give each its own **Base topic**. If you use another discovery prefix in Home Assistant, enter the same one on the page. Without a prefix, Home Assistant doesn't find the unit by itself.

To stop using MQTT, clear **Broker** and click **Store**. The add-on then removes its entities from Home Assistant.

[MQTT topics](mqtt-topics.md) lists what the add-on publishes.
