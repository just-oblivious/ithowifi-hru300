# Set the mode, the demand, or a timer

You can set these for the whole house. If your unit has Duo Zone, you can also set them for the living zone and the sleeping zone. You can do this on the main screen of the add-on's page. For Home Assistant or MQTT, first [connect the add-on to MQTT](mqtt.md).

On the main screen, each zone shows where its last change of a mode or a demand came from: a remote, MQTT, or the web page. The CO₂ sensors and the unit itself count as a remote.

## Use Home Assistant

The device **HRU 300** has these controls for each zone and for the house:

- **Living zone mode** sets the mode. It is "unknown" during a timer.
- **Living zone demand** sets how much air the zone asks for in auto and auto-night.
- **Living zone timer 10 min** runs the zone on high for 10 minutes. There are also buttons for 20 and 30 minutes. Home Assistant hides them at first.

The names of the other controls start with **Sleeping zone** and **House**. Without Duo Zone, there are only those for the house.

[Automate the ventilation](home-assistant.md#automate-the-ventilation) has examples that control the zones by CO₂, humidity, and presence.

## Use MQTT

Send a JSON object to `hru300/zone/living/set`, `hru300/zone/sleeping/set`, or `hru300/zone/house/set`:

| Message | Effect |
|---|---|
| `{"mode": "high"}` | sets the mode |
| `{"mode": "auto", "demand": 45}` | sets the mode to auto, with a demand of 45 % |
| `{"demand": null}` | ends the demand of the add-on and goes back to that of the zone's sensor |
| `{"timer": 20}` | runs the zone on high for 20 minutes |

[MQTT topics](mqtt-topics.md#zone) lists the modes. The outcome of the command arrives on `hru300/result`.

## While you pair remotes

While the unit pairs or clears remotes and sensors, the operating mode is **Pairing**. The add-on then refuses modes, demands, and timers, because its messages can disturb the pairing. Overrides keep working. Set the mode again about two seconds after you have left the menu of the unit.

## Without Duo Zone

The house takes the modes low, medium, high, and auto. Its demand works in auto, and sets the speed of the fan between the minimum ventilation and high. This was tested only in simulation.

## Modes that affect both zones

- If you set one zone to auto-night, the other one follows. If you then set one zone to another mode, the other one goes to auto.
- In low and medium, the house doesn't hold back a zone that asks for more air.
- If you set the house to auto, both zones go to auto. This has no effect when the house is already in auto. To end auto-night, set one of the zones to auto.
- The unit accepts auto-night only if it knows a CO₂ sensor. Otherwise the outcome is `not_confirmed`.

## How long a demand lasts

The last demand counts, whether it came from you or from the zone's sensor. Without a new one, a demand stays until you change it.

If an automation sets the demand, set a limit, so that the unit doesn't keep the last demand when the automation stops:

1. Make the automation send the demand again every few minutes, also when it hasn't changed.
2. On the add-on's page, open **MQTT**, enter the number of minutes after which a demand ends under **Time limit**, and click **Store**. Choose at least twice the time between two messages.

The unit forgets a demand when it loses power. The add-on sends the demand again within two minutes after the power is back, but only if the demand was at least 30 seconds old. A limit starts again at that moment. The add-on doesn't send a mode again. The unit starts in auto.
