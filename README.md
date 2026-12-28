# ithowifi-hru300

This firmware connects an Itho Daalderop HRU ECO 300 ventilation unit to Home Assistant. It runs on the ithowifi add-on, a small WiFi board that connects to the unit. It replaces the firmware that comes with the add-on, and you can always go back.

ithowifi supports many Itho units. This firmware is only for the HRU ECO 300, and covers more of what that unit can do, such as separate control of the two zones of a unit with Duo Zone.

This is an independent project. Itho Daalderop and NRG.Watch don't make or support it.

![The Unit page of the add-on: a drawing of the air through the unit with temperatures and flows, the display of the unit, the remotes and sensors, and the controls for the house and both zones](docs/images/unit.png)

The add-on has its own web page, here with a simulated unit with Duo Zone.

## What you get in Home Assistant

Home Assistant finds the unit by itself through MQTT. You don't need a custom integration or YAML. The device **HRU 300** has these entities:

- Sensors for the temperatures, the air flows, the fan speed, the bypass, the frost valve, and the operating mode.
- For the whole house, a mode, a demand for air, and timers of 10, 20, and 30 minutes. With Duo Zone, the living zone and the sleeping zone have these too.
- The CO₂ value of each zone, if the unit has CO₂ sensors. Each remote and sensor also is a device of its own.
- Warnings for faults and the filter, and buttons to reset the filter warning.
- The desired indoor temperature, and overrides that replace a sensor value or set a valve or the fan speed. These work only after you allow them.

After each command, the add-on checks whether the unit has taken it over, and tells you if it hasn't. Your remotes and CO₂ sensors keep working. If Home Assistant or the add-on stops, the unit goes on by itself.

This automation sets the whole house to high while the bathroom is humid, and then back to auto:

```yaml
triggers:
  - trigger: numeric_state
    entity_id: sensor.bathroom_humidity
    above: 75
    id: high
  - trigger: numeric_state
    entity_id: sensor.bathroom_humidity
    below: 65
    id: auto
actions:
  - action: select.select_option
    target:
      entity_id: select.hru_300_house_mode
    data:
      option: "{{ trigger.id }}"
```

The add-on also has its own web page, with a diagram of the unit, its settings, and a log of the messages inside the unit.

## What you need

- An Itho Daalderop HRU ECO 300. See [Supported units](#supported-units).
- The ithowifi add-on in the [kit for the HRU 250 and HRU 300](#buy-the-add-on).
- An MQTT broker, and the MQTT integration in Home Assistant. If you have neither, the [Mosquitto broker app](https://www.home-assistant.io/integrations/mqtt/) is the usual choice.

### Supported units

The article number is on the sticker of the unit. An "x" is any digit.

| Unit | Article number | Works with this firmware |
|---|---|---|
| HRU ECO 300 R Duo Zone | 03-00502 | Yes, tested on a real unit |
| HRU ECO 300 R and P | 03-0030x, 03-00500, 03-00501 | Yes, but tested only in simulation. There are no zones, so you control the whole house. |
| HRU ECO 250 R and P | 03-0021x | Unknown. It reports the same type as the HRU ECO 300, so the add-on accepts it. |
| HRU 300 V, HRU 375 V, and HRU 400 | 03-00851, 03-00853, 03-00584, 03-00632 | No. The add-on can't be wired to them. Use ithowifi, which controls them by radio. |

Version 10 of the fan's own firmware is recommended, because this project was built for it and tested with it. If your unit has a white housing and an older version, you can upgrade it with the service tool of Itho Daalderop.

### Buy the add-on

The [NRG.Watch webshop](https://www.nrgwatch.nl) sells the add-on. Order the [non-CVE set for the HRU 250 and HRU 300](https://www.nrgwatch.nl/products/itho-non-cve-set-voor-hru-250-hru-300), which includes the adapter that these units need. The CVE add-on is for other units and doesn't work with this firmware.

ithowifi needs the RF module of that set to control an HRU ECO 300. This firmware doesn't use it.

## Get started

1. Install the add-on with the [manual of NRG.Watch](https://www.nrgwatch.nl/en/pages/manual), and connect it to your WiFi.
2. Get `firmware.bin`. Until the first release, you have to [build it yourself](docs/developer/build-and-test.md#build-the-firmware).
3. [Install the firmware](docs/user/install-and-go-back.md#install) on the update page of ithowifi. It takes over the WiFi settings.
4. [Connect the add-on to MQTT and Home Assistant](docs/user/mqtt.md).

If you already use ithowifi with Home Assistant, read [Move Home Assistant from ithowifi](docs/user/move-home-assistant.md) before you install anything.

After the installation, you have 15 minutes to click **Keep this firmware**. If you don't, the add-on goes back to ithowifi. You can also [go back later](docs/user/install-and-go-back.md#go-back-to-ithowifi).

## Before you rely on it

The firmware is new, and every release before version 1.0.0 is a beta. So far, it has run on one real unit, an HRU ECO 300 with Duo Zone, and in simulation. [Results on the real unit](docs/developer/real-unit-results.md) lists what was tested there.

**Warning:** Overrides and settings change how the unit works at a low level. A wrong value can damage the unit or switch off its frost protection. The add-on refuses both until you allow them.

The page and the MQTT connection aren't encrypted. Use the add-on only in a network that you trust, and [set a password](docs/user/install-and-go-back.md#protect-the-page-with-a-password) for the page.

## Documentation

For users:

- [Install the firmware and go back to ithowifi](docs/user/install-and-go-back.md)
- [Connect the add-on to MQTT and Home Assistant](docs/user/mqtt.md)
- [Use the unit in Home Assistant](docs/user/home-assistant.md), with a dashboard card and examples of automations
- [Move Home Assistant from ithowifi](docs/user/move-home-assistant.md)
- [Set the mode, the demand, or a timer](docs/user/zones.md)
- [Reset the filter warning and the fault history](docs/user/filter-and-faults.md)
- [Override a sensor or a valve](docs/user/overrides.md), to keep the unit running with a broken sensor or to operate the bypass by hand
- [Change a setting of the unit](docs/user/settings.md), and the [list of settings](docs/user/settings-list.md)
- [MQTT topics](docs/user/mqtt-topics.md)
- [Look at the messages and create a debug package](docs/user/debug.md)

For developers:

- [Contribute a change](docs/developer/contributing.md)
- [Build and test the firmware](docs/developer/build-and-test.md)
- [How the firmware works](docs/developer/firmware.md)
- [The protocol library](docs/developer/protocol-library.md)
- [Results on the real unit](docs/developer/real-unit-results.md) and [simulation results](docs/developer/simulation-results.md)

## Report a problem

[Create a debug package](docs/user/debug.md#create-a-debug-package) and add it to your report. The page shows what the package contains before you download it.

Don't report problems with this firmware to ithowifi or NRG.Watch.

## Credits

This project exists thanks to the [ithowifi project](https://github.com/arjenhiemstra/ithowifi), which designed the add-on and showed how to talk to Itho units. If you own another Itho unit, use ithowifi.

## License

[GPL-3.0-or-later](LICENSE)

## AI assistance

This project was created with AI assistance from Claude. The code was checked against how the unit really behaves:

- **Firmware research:** The behavior of the unit comes from the ithowifi project, research of the firmware, and recordings of the messages inside the unit.
- **Bus sniffing:** On a real unit, the add-on recorded 326,000 messages in three hours. Recordings of pairing sessions were also played back into the protocol code.
- **Simulation:** The protocol code ran in a simulation of the unit. The tests included lost and damaged messages. The whole firmware of the add-on also ran in simulation, with MQTT and Home Assistant.
- **Unit tests:** The message handling, the checks on outgoing messages, and the retries have tests that run without hardware.
- **Real unit:** Updates, the return to ithowifi, the first-time setup, power cuts, modes, demands, timers, a sensor override, and a change of a setting were tried on an HRU ECO 300 with Duo Zone. The longest completed run without a restart took 24 hours. A later version crashed once after four and a half hours, and that is fixed.

Not everything has been tried on a real unit. See the [results on the real unit](docs/developer/real-unit-results.md) and the [simulation results](docs/developer/simulation-results.md).
