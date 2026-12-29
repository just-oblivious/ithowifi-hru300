# Install the firmware and go back to ithowifi

You need an ithowifi add-on with the I2C sniffer, connected to an Itho Daalderop HRU ECO 300. The README lists the [supported units](../../README.md#supported-units). The firmware uses the WiFi settings of ithowifi and doesn't change ithowifi's files or settings.

This version reads the unit and can publish the values to [MQTT and Home Assistant](mqtt.md). It can also set [modes, demands, and timers](zones.md) and [reset the filter warning](filter-and-faults.md). If you allow it, it can set [overrides](overrides.md) and [settings](settings.md) too.

If you use ithowifi with Home Assistant, first read [Move Home Assistant from ithowifi](move-home-assistant.md).

## Install

1. In ithowifi, open the update page and upload `firmware.bin`.
2. Wait about a minute, and open the same address in your browser.
3. Follow the steps on the page. They cover the password, your unit, and MQTT. If the add-on has no WiFi settings yet, they start with WiFi.
4. If the page shows what you expect, click **Keep this firmware** within 15 minutes.

If you do nothing, the add-on goes back to ithowifi after 15 minutes. It also goes back if the new firmware keeps crashing.

## Protect the page with a password

Without a password, everyone on your network can use the page. You can set one during the first start, or later under **Password**. It protects everything on the page, including firmware uploads. MQTT doesn't use it, because your broker has its own login.

The connection to the add-on isn't encrypted, so choose a password that you use nowhere else.

If you forget the password:

1. Hold the **Fail safe** button on the board while the add-on starts, until the page opens. The page then asks for no password until the next restart.
2. Open the page and set a new password under **Password**. The old password isn't needed.
3. Restart the add-on under **Firmware**.

Read the warning about this button at the end of this page first.

## Read the unit

The add-on asks the unit for all its values. After about half a minute, the page shows them. To let the add-on only listen for a while, open **Debug** and click ![Dotted arrows for receiving and sending](../images/icons/pause-sending.svg) **Pause sending**. After a restart it sends again.

## Change the network or the name

Under **WiFi**, you can choose another network, a fixed address, and the name of the add-on. The first-time setup asks for these too.

Type a fixed address, its mask, and its gateway as four numbers without extra zeros, such as `192.168.1.50`. The page refuses `192.168.001.050`.

The page opens at `http://<name>.local`, by default `http://ithowifi-hru300.local`. This doesn't work on every device and network. If it doesn't open, use the address of the add-on from your router. A name that you gave to the add-on in ithowifi stays.

## Clear the settings of the add-on

Under **Firmware**, click **Clear add-on settings**. This removes the password, WiFi, MQTT, the permission for overrides and settings, and the stored demands. The first-time setup then starts again.

The firmware stays, and so do the settings of the ventilation unit. The add-on goes back to the WiFi settings of ithowifi, or starts its access point if there are none. Home Assistant keeps the old device until you delete it there.

## Go back to ithowifi

Under **Firmware**, click **Start the previous firmware**. This works until you upload another file. After that, upload ithowifi's own firmware file on the same page.

## If the page doesn't open

The add-on starts an access point when it has no WiFi connection for a minute. While a device uses the access point, the add-on tries your own network only every 5 minutes.

1. Connect to the access point. Its name is the name of the add-on, `ithowifi-hru300` unless you have changed it. Its password is the one that you set for ithowifi's access point, or `hru300-setup` if there was none.
2. Wait until your phone opens the page by itself. If it doesn't, open `http://192.168.4.1` in your browser.
3. Under **WiFi**, choose your network, enter its password, and click **Store and restart**. If your network isn't in the list, choose **Another network…** and type its name.

You can also start the access point yourself. Hold the **Fail safe** button on the board while the add-on starts. Some boards call it **Fail save** or **default**. The add-on finds the ventilation unit again within 10 seconds after you let go.

**Warning:** Don't press that button while ithowifi starts. ithowifi then erases its settings.
