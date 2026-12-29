# Look at the messages on the bus

The **Debug** screen shows the messages between the fan, the display, the RF Bridge, and the add-on. The RF Bridge is the part of the unit that talks to the remotes and the sensors. You don't need this screen for normal use.

To report a problem, [create a debug package](#create-a-debug-package).

## Read the log

Each source has its own color: the fan, the display, the RF Bridge, and the add-on. **Other** is for damaged messages and for the service tool.

![The log on the Debug screen, with a status message of the fan opened. A table shows the bytes, the names, and the values, such as the temperatures and the flows.](../images/debug.png)

Click on a message to see the meaning of each byte. The log then stops moving until you click ![Orange pause symbol](../images/icons/resume.svg) **Resume**. The factory calibration in the settings isn't decoded.

The icons show their name when you point at them.

| control | effect |
|---|---|
| **Find** | Shows only the messages that contain all of your words. |
| ![Funnel](../images/icons/filter.svg) **Filter** | Opens the menu with the options below. The funnel is blue when you have changed one. |
| ![Pause symbol](../images/icons/hold.svg) **Hold**<br>![Orange pause symbol](../images/icons/resume.svg) **Resume** | Stops the movement of the log, so that you can read it, or follows the log again. The button is orange while the log is on hold. |
| ![Trash can](../images/icons/clear.svg) **Clear** | Removes all messages from the page. |
| ![Dotted arrows for receiving and sending](../images/icons/pause-sending.svg) **Pause sending**<br>![The arrow for sending ends in a cross](../images/icons/resume-sending.svg) **Resume sending** | Lets the add-on only listen, or lets it send again. While it only listens, the button is orange, the values on the page can get old, and commands don't work. Messages under [Send a message](#send-a-message) still go out. |
| ![Download symbol](../images/icons/save.svg) **Save** | Saves all messages that the page still has, also the hidden ones. |
| **Save the first messages after the start** | Saves about the first minute after the add-on started. |

The **Filter** menu has these options:

| option | effect |
|---|---|
| **Fan**, **Display**, **RF Bridge**, **Add-on**, **Other** | Shows or hides the messages from that source. |
| **Fan to RF Bridge** | Shows the messages between the fan and the RF Bridge too. There are many each second. |
| **Add-on only** | Shows only the messages of the add-on and their answers. |

The number next to each option tells how many of its messages the page has, whatever you typed in **Find**. The messages between the fan and the RF Bridge count only for **Fan to RF Bridge**, not for their source. The messages for **Add-on only** also count for their source.

The page keeps at most 100,000 messages. At that limit, it drops the oldest 25,000. On a unit with Duo Zone, the page therefore has about the last 40 to 50 minutes. The text next to the **Filter** menu tells when the page has dropped messages.

About once a minute, the log shows three short pieces that say **Broken off**. The RF Bridge then failed to send a message and sent it again. This happens inside the unit, and nothing gets lost.

A few times a day, the **Log** screen can say that the data line of the bus was held low for about 490 ms. The fan then broke off a message to the display. The unit goes on by itself, so you don't have to do anything.

The add-on and the display use the same address. When the fan answers a question that both have asked, the log can show the answer with the wrong one.

## Send a message

1. Click **Allow sending**. Every restart of the add-on switches this off again.
2. Choose the fan or the RF Bridge, and fill in the fields. The class, the register, and the data are hexadecimal.
3. Click **Send**. The log marks your message and its answer.

The add-on refuses messages that change something it doesn't know, and messages that can restart the fan or erase its settings. Settings also need the permission under **Settings**. You can't send overrides here, because the add-on has to count them. Use [MQTT](mqtt-topics.md) for those.

## Create a debug package

A debug package is one file with everything that helps to find a problem. The add-on doesn't send it anywhere.

1. If you can repeat the problem, open **Debug** and keep it open while the problem happens.
2. Within half an hour after the problem, click **Create the package** under **Debug package**. Later, the page may have dropped the messages from that moment. The add-on first reads the registers of the RF Bridge, which takes about a minute. The button counts down the estimated time. This changes nothing in the unit.
3. To see what the file contains, open its parts on the page.
4. Click **Download**, and add the file to your report.

The table on the page lists the contents. The package has no passwords, no name of your WiFi network, no name or addresses of the add-on, and no address or username of your MQTT broker.

It does have CO₂ values, demands, and the buttons that someone pressed, which can show when someone was at home. It also has the RF IDs of your remotes. Think about that before you publish the file.

If the add-on can't read the registers, for example while the unit pairs remotes, it still creates the package without them.
