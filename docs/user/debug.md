# Look at the messages on the bus

The **Debug** screen shows the messages between the fan, the display, the bridge, and the add-on. You don't need it for normal use.

## Read the log

Each source has its own color: the fan, the display, the bridge, and the add-on. **Other** is for damaged messages and for the service tool.

Click on a message to see the meaning of each byte. The log then stops moving until you click **Follow the log**. The factory calibration in the settings isn't decoded.

| control | effect |
|---|---|
| **Fan**, **Display**, **Bridge**, **Add-on**, **Other** | Shows or hides the messages from that source. |
| **Also what the fan asks the bridge** | Shows the messages between the fan and the bridge too. There are many each second. |
| **Only the add-on and its answers** | Hides all other messages. |
| **Find** | Shows only the messages that contain all of your words. |
| **Clear the log** | Removes all messages from the page. |
| **Pause reading** | Stops the add-on's own queries. Commands don't work either until you click **Go on reading**. |
| **Save** | Saves all messages since you opened the page or cleared the log, also the hidden ones. |

About once a minute, the log shows three short pieces that say **Broken off**. The bridge then failed to send a message and sent it again. This happens inside the unit, and nothing gets lost.

The add-on and the display use the same address. When the fan answers a question that both have asked, the log can show the answer with the wrong one.

## Send a message

1. Click **Allow sending**. Every restart of the add-on switches this off again.
2. Choose the fan or the bridge, and fill in the fields. The class, the register, and the data are hexadecimal.
3. Click **Send**. The log marks your message and its answer.

The add-on refuses messages that change something it doesn't know, and messages that can restart the fan or erase its settings. Settings also need the permission under **Settings**. You can't send overrides here, because the add-on has to count them. Use [MQTT](mqtt-topics.md) for those.
