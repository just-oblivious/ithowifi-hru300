# Install the firmware and go back to ithowifi

You need an ithowifi add-on with the I2C sniffer, in an Itho Daalderop HRU ECO 300. The firmware uses the WiFi settings of ithowifi and doesn't change ithowifi's files or settings.

This version reads the unit and can publish the values to [MQTT and Home Assistant](mqtt.md). It can also set [modes, demands, and timers](zones.md) and [reset the filter warning](filter-and-faults.md). If you allow it, it can set [overrides](overrides.md) and [settings](settings.md) too.

## Install

1. In ithowifi, open the update page and upload `firmware.bin`.
2. Wait about a minute, and open the same address in your browser.
3. If the page shows what you expect, click **Keep this firmware** within 15 minutes.

If you do nothing, the add-on goes back to ithowifi after 15 minutes. It also goes back if the new firmware keeps crashing.

## Read the unit

The add-on asks the unit for all its values. After about half a minute, the page shows them. To let the add-on only listen for a while, open **Debug** and click **Pause reading**. After a restart it reads again.

## Go back to ithowifi

Under **Firmware**, click **Start the previous firmware**. This works until you upload another file. After that, upload ithowifi's own firmware file on the same page.

## If the page doesn't open

The add-on starts an access point when it has no WiFi connection for a minute.

1. Connect to the access point. Its name is the host name of the add-on. Its password is the one that you set for ithowifi's access point, or `hru300-setup` if there was none.
2. Open `http://192.168.4.1`.
3. Under **WiFi**, enter your network and click **Store and restart**.

You can also start the access point yourself. Hold the **Fail save** button on the board while the add-on starts. Some boards call it **default**.

**Warning:** Don't press that button while ithowifi starts. ithowifi then erases its settings.
