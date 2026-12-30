# Install the firmware and go back to ithowifi

You need an ithowifi add-on with the I2C sniffer, connected to an Itho Daalderop HRU ECO 300. The README lists the [supported units](../../README.md#supported-units). The firmware uses the WiFi settings of ithowifi and doesn't change ithowifi's files or settings.

If you use ithowifi with Home Assistant, first read [Move Home Assistant from ithowifi](move-home-assistant.md).

## Install

1. In ithowifi, open the update page and upload `firmware.bin`.
2. Wait about a minute, and open the same address in your browser.
3. Follow the steps on the page. They cover the password, your unit, and MQTT. If the add-on has no WiFi settings yet, they start with WiFi.
4. If the page shows what you expect, click **Keep this firmware** within 15 minutes.

If you do nothing, the add-on goes back to ithowifi after 15 minutes. It also goes back if the new firmware keeps crashing.

To use the unit in Home Assistant, [connect the add-on to MQTT](mqtt.md).

## Protect the page with a password

Without a password, everyone on your network can use the page. You can set one during the first start, or later under **Password**. It protects everything on the page, including firmware uploads. MQTT doesn't use it, because your broker has its own login.

The connection to the add-on isn't encrypted, so choose a password that you use nowhere else.

**Warning:** Don't press the **Fail safe** button while ithowifi starts. ithowifi then erases its settings.

If you forget the password of this firmware:

1. Hold the **Fail safe** button on the board while the add-on starts, until the page opens. The page then asks for no password until the next restart.
2. Open the page and set a new password under **Password**. The old password isn't needed.
3. Restart the add-on under **Firmware**.

## Change the network or the hostname

Under **WiFi**, you can choose another network, a fixed address, and the hostname of the add-on. The first-time setup asks for these too.

Type a fixed address, its mask, and its gateway as four numbers without extra zeros, such as `192.168.1.50`. The page refuses `192.168.001.050`.

The page opens at `http://<hostname>.local`, by default `http://ithowifi-hru300.local`. This doesn't work on every device and network. If it doesn't open, use the address of the add-on from your router. A hostname that you gave to the add-on in ithowifi stays.

## Open the page at your own domain

The page always opens at the IP address of the add-on, at its hostname, and at `http://<hostname>.local`. It also opens at the names that many routers make, such as `http://<hostname>.lan`. The add-on refuses other addresses. A website could otherwise point its own domain at the add-on and control your ventilation from your browser.

If your network has its own domain, such as `example.com`, or your router uses another ending, such as `fritz.box`, allow it:

1. Open the page at the IP address of the add-on or at its `.local` name.
2. Under **WiFi**, open **Advanced**.
3. Add the domain to **Allowed domains**, with a space before it. Leave out `http://`.
4. Click **Store and restart**.

With `example.com` in the list, the page opens at `http://<hostname>.example.com` and at `http://example.com`. For a name that doesn't start with the hostname, add the whole name, such as `fan.example.com`.

**Warning:** Add only domains that are yours. Whoever controls a domain in this list can make a website that controls the add-on. Never add only the last part of a public domain, such as `com`.

The page doesn't work over `https://`, also not through a proxy.

The list starts with `home home.arpa internal lan localdomain`. Nobody can register a public domain with these endings. You can remove the ones that you don't use. **Use ithowifi's WiFi settings** brings the first list back.

## Clear the settings of the add-on

Under **Firmware**, click **Clear add-on settings**. This removes the password, WiFi, MQTT, the permission for overrides and settings, and the stored demands. The first-time setup then starts again.

The firmware stays, and so do the settings of the ventilation unit. The add-on goes back to the WiFi settings of ithowifi, or starts its access point if there are none. Home Assistant keeps the old device until you delete it there.

## Go back to ithowifi

Under **Firmware**, click **Start the previous firmware**. This works until you upload another file. After that, upload ithowifi's own firmware file on the same page.

## If the page doesn't open

The add-on starts an access point when it has no WiFi connection for a minute. While a device uses the access point, the add-on tries your own network only every 5 minutes.

1. Connect to the access point. Its name is the hostname of the add-on, `ithowifi-hru300` unless you have changed it. Its password is the one that you set for ithowifi's access point, or `hru300-setup` if there was none.
2. Wait until your phone opens the page by itself. If it doesn't, open `http://192.168.4.1` in your browser.
3. Under **WiFi**, choose your network, enter its password, and click **Store and restart**. If your network isn't in the list, choose **Another network…** and type its name.

You can also start the access point yourself. Hold the **Fail safe** button on the board while the add-on starts. Some boards call it **Fail save** or **default**. The add-on finds the ventilation unit again within 10 seconds after you let go.
