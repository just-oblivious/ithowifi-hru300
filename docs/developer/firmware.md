# How the firmware works

This version shows the state of the unit, the log, and every message on the I2C bus, and it publishes the state to an MQTT broker. It can change modes, demands, timers, overrides, and settings in the unit, and reset the counters of the filter and the faults.

## The order of the start

`app_main()` starts the parts in this order:

1. `log` keeps the latest 100 log lines for the web page.
2. `recovery` decides whether this firmware may run.
3. `bus_task` looks for the board and starts the sniffer. After three crashes in a row, the firmware skips this step.
4. `network` connects to WiFi or starts the access point.
5. `control` gets ready for commands. MQTT and the page both use it, so the same names, messages, and checks apply to both.
6. `mqtt` connects to the broker. After three crashes in a row, the firmware skips this step.
7. `login` reads the password of the page.
8. `web` serves the page and accepts updates.

The bus comes before the network because the fan and the add-on start at the same moment after a power cut. The first messages are over by the time that WiFi connects. `bus_task` keeps them in a buffer of 40 kB, which holds about a minute. `/api/bus/first` returns them.

After a power cut, the add-on sends nothing until the fan asks the display for its nodes, which is about 6.4 s after the start. In a test with queries from the first second, the display missed the fan's first call and answered the second one, a second later. Without a sign of the fan, the add-on starts after 15 s.

## Recovery

The add-on has a USB port for flashing, but most users only update over WiFi. A firmware that can't connect must therefore undo itself.

A new firmware is on trial until the user keeps it. The add-on goes back to the firmware in the other app partition in these cases:

- Nobody keeps the firmware within 15 minutes.
- The trial needs a fourth start.
- The firmware crashes, and the bootloader supports rollback. The bootloader then switches back at the next start.
- A firmware that the user kept crashes six times in a row. A start that lasts 5 minutes sets this count back to 0.

After six crashes, the add-on stores the checksum of the firmware that crashed and starts the other one. That firmware stays without a trial, because its trial would end with a return to the crashes. The add-on removes the checksum when the firmware that crashed runs for 5 minutes, or when the user keeps it.

`recovery` counts the starts itself because an update over WiFi doesn't replace the bootloader, and an old bootloader may not support rollback. `/api/info` shows in `bootloader_rollback` whether it does. This is only visible during the first start after an update.

A bootloader with rollback also waits for a confirmation when the add-on returns to a firmware that the user kept earlier. `recovery` gives it at the start of that firmware. Otherwise, the bootloader would reject the firmware at the next start.

An upload overwrites the previous firmware. The add-on refuses an upload during the trial, because the previous firmware is then the only way back.

`/update` also accepts other firmware for the ESP32, so that you can return to ithowifi. The firmware has to be built with ESP-IDF 3.3 or later, because `/update` looks for the app description that ESP-IDF adds since that version. `/update` checks the start of the file before it erases anything. A bootloader or a file for another chip leaves the previous firmware in place. Damage further on in the file only shows after the upload, and the previous firmware is then gone.

The page offers the previous firmware only if the whole image is valid. `recovery` checks the image when the page first asks for it, and again after an upload.

### After a crash

ESP-IDF writes where the crash was to the `coredump` partition, which ithowifi uses in the same way. At the next start, the log shows the task and the addresses. To turn the addresses into lines of code, use the `firmware.elf` of the version that crashed:

```sh
xtensa-esp32-elf-addr2line -pfiaC -e firmware.elf <addresses>
```

`stack_free` in `/api/info` shows the least stack in bytes that each task has ever had left.

## MQTT

`publish` is a task of its own, because a message can take seconds to leave on a bad network. The bus task only marks which parts of the state have changed. `publish` builds the JSON of those parts and sends it if it differs from the last message.

`lib/addon/src/discovery.cpp` holds the entities for Home Assistant. Each has its own retained message. After every connection the add-on goes through the list every 10 seconds and sends what is new, because the unit reports some values only after a while. An entity that has been published stays, also when its value is empty later.

When the user changes the broker, the base topic, or the discovery prefix, the add-on first removes its old messages from the broker.

The MQTT client's own task has little stack, so it only puts a command in a queue. `publish` parses the command, gives it to the library, and reports the result when the library is done. When the connection ends, the add-on empties the queue. Otherwise a command could run hours later, after the next connection. `lib/addon/src/commands.cpp` checks the keys, and the library checks the values.

cJSON calls itself for each level of nesting, and its default limit of 1000 levels takes more stack than any task has. `CMakeLists.txt` therefore sets `CJSON_NESTING_LIMIT` to 8.

## The access point and your own network

Without a connection, the add-on tries your network every 15 seconds. Each attempt interrupts the access point. While a device uses the access point, the add-on therefore tries only every 5 minutes. It doesn't stop trying, because a phone can join the access point by itself and stay there.

## The page opens by itself on the access point

A phone that joins a network asks for a known website, to find out if there is internet. While the access point is on, `network` answers every DNS query there with `192.168.4.1`. `web` sends requests for other websites on to the page. The phone then shows the page in a window of its own. That window closes when the add-on restarts.

Both work only on the access point. The add-on doesn't answer DNS queries on your own network. A request for another website still can't change anything, because every command needs the add-on's address or name in its `Host` header.

## ithowifi's data stays intact

The partition table is the same as ithowifi's. The firmware reads the WiFi settings from `wifi.json` in ithowifi's file system, which it opens read-only. Its own values are in the NVS namespace `hru300`.

The WiFi settings are one string in there, and the MQTT settings are another one. `lib/addon/src/record.cpp` packs and unpacks them. If a write fails or the power goes, the old settings are still complete. Separate values would then mix, and the add-on could send the old password to a new broker. Don't use a blob for this. When NVS in ESP-IDF 5.5.0 replaces a blob, a power cut at the wrong moment [loses the old and the new one](simulation-results.md#a-power-cut-while-the-add-on-stores-settings).

Earlier versions stored each setting as a value of its own. The firmware still reads those, until you store new settings. It doesn't remove them then. An earlier version therefore starts with the settings from before that change.

Three defaults of ESP-IDF would write to the shared NVS partition or erase it. The firmware turns them off:

- Examples erase the partition when `nvs_flash_init()` fails. `storage` goes on without storage.
- The WiFi driver stores its configuration. `network` sets `nvs_enable` to `false`.
- The radio stores its calibration. `sdkconfig.defaults` disables `CONFIG_ESP_PHY_CALIBRATION_AND_DATA_STORAGE`.

## The I2C bus

The fan, the display, and the add-on all send as masters. The add-on needs to see every message, also those that aren't for it.

The board has two extra pins for that. `sniffer` gets an interrupt at a start condition and then follows both lines until the stop condition. A long message keeps core 1 busy for up to 8 ms, so everything else runs on core 0. The interrupt handler uses only RAM, because the flash chip isn't available during a flash write.

If the clock stands still for 2 ms, the handler stops and waits for the next edge. It also stops after 100 ms of messages without a pause. If it stayed longer than 300 ms, the interrupt watchdog would restart the add-on. `/api/info` counts in `held` how often the handler stopped with the data line low, and in `cut` how often it stopped after 100 ms. The log shows how long something held the data line low, if that took more than 50 ms. On the real unit, this [happens a few times a day](real-unit-results.md#the-data-line-stays-low-for-half-a-second).

`sender` drives the I2C peripheral itself. The driver of ESP-IDF 5.5 sends clock pulses when it finds the bus busy, and those would damage a message between the fan and the display. `sender` never sends while the bus is busy. After a collision it resets only its own peripheral.

`bus_task` gives every message to the [protocol library](protocol-library.md). The library and `Bus::send()` both check whether the add-on may change something. To a unit that the firmware doesn't know, only queries and reads pass. To a known unit, the registers of the house and the zones and the resets of the filter and the faults also pass. Overrides and changes of settings need the permission of the user as well. `bus::allowControl()` stores that permission and gives it to the library with `allowOverridesAndSettings()`. The filter resets have the message class of the service menus, where even a query can change something. `mayLeave()` therefore compares them byte by byte and stops everything else in that class.

The add-on gets its power from the fan, so a power cut erases the memory of both. `keepDemands()` therefore stores the demands of the add-on in the NVS number `demands`, one byte for each zone. It looks every 15 s and stores a demand that is the same twice in a row, which saves writes to the flash. After a power cut it waits 90 s before it sends the demands, because each CO₂ sensor reports a demand of 0 when the bridge first hears it. After another restart it waits 10 s. If a message with a demand fails, it tries again every 15 s, up to 20 times, and keeps the stored demand until then.

The add-on starts with queries after every restart. ![Dotted arrows for receiving and sending](../images/icons/pause-sending.svg) **Pause sending** on the **Debug** screen stops them.

## The web server

A website that is open in your browser can send requests to the add-on. The add-on therefore refuses every change and every websocket whose `Origin` header names another website. For these requests, it also refuses a `Host` header that is neither an IP address nor its own name. Requests that only read, such as `/api/state`, don't have these checks. Only a password protects them.

| path | method | content |
|---|---|---|
| `/` | GET | the page |
| `/api/info` | GET | the firmware, the network, and the counters of the bus |
| `/api/state` | GET | everything that is known about the unit |
| `/api/settings` | GET | the settings of the unit with their ranges and explanations |
| `/api/registers` | GET | the registers of the RF bridge and its nodes that the last `registers/read` found, or the Modbus exception of a node that refused |
| `/api/bus` | POST | `{"reading": true}` or `false`, `{"control": true}` or `false`, `{"injection": true}` or `false`, or `{"demand_limit": 60}` in minutes |
| `/api/bus/first` | GET | the messages since the start: milliseconds, `1` if the message is valid, and the bytes |
| `/api/firmware` | POST | `{"action": "keep"}`, `"previous"`, `"restart"`, or `"clear"`. The last one removes everything that the add-on has stored, except which firmware you have kept. |
| `/api/wifi` | GET | the WiFi settings without the password, and the networks of the last search |
| `/api/wifi` | POST | new WiFi settings, `{"search": true}`, or `{"forget": true}`. Without `password`, the stored one stays, but only for the same network. |
| `/api/mqtt` | GET, POST | the MQTT settings, without the password in the answer. A POST without `password` keeps the stored one, but only for the same broker and username. |
| `/update` | POST | a firmware file as `application/octet-stream` |
| `/ws` | websocket | commands from the page, and everything that changes |

### The websocket

A page sends a command with the topic and the message of MQTT, and with a number of its own from 0 to 4,294,967,295. The add-on ignores a command with another `id`. This is an example:

```json
{"id": 1, "command": "zone/living", "payload": "{\"mode\": \"low\"}"}
```

The add-on sends these objects:

| member | content |
|---|---|
| `state` | the parts of the state that have changed: `device`, `status`, `zones`, `overrides`, `hold_left`, `remotes`, and `addon`. A new page gets all of them. `hold_left` is the number of seconds until the overrides end, and changes every second. |
| `results` | for each finished command its `id`, `outcome`, and `reason` |
| `log` | new log lines. If `whole_log` is true, they replace the ones that the page has. A long log comes in several messages, because one large message needs too much memory. Only the first has `whole_log` set to true. |
| `bus` | new bus messages: milliseconds since the start, which begin again at 0 after 49.7 days, `0` for a damaged message, `1` for a whole one, or `2` for one from the add-on, and the bytes |

Every page gets the same objects, so a page ignores results with an unknown `id`.

A browser closes a websocket that receives invalid UTF-8. `quoted()` in `lib/hru300/src/json.cpp` therefore replaces it with U+FFFD. Use that function for every text that comes from outside, such as the payload of an MQTT command.

After 2 seconds without news, the add-on sends an empty object. An add-on that restarts, or loses its power or WiFi, doesn't close the connection, and a page that only listens doesn't notice that. The page therefore takes the connection for lost after 8 seconds without a message, shows a warning, and connects again. Until that works, the whole page is dim and takes no input. It doesn't count the seconds of its own firmware upload, because the add-on sends nothing then.

A page has three commands that MQTT doesn't have. `settings/read` reads all settings of the unit again. `registers/read` reads the registers of the RF bridge for `/api/registers`. Both ignore their payload.

`inject` sends a message on the bus for debugging. Its payload is the message in hexadecimal without the checksum, such as `8280A4010400`. It works only after `{"injection": true}`, which every restart switches off, and it passes the same checks as every other message.

The page decodes the messages itself. The add-on only sends the bytes.

The page also puts the debug package together, in `makePackage()`. If you add something to the package, add it to the table on the **Debug** screen too, because that table tells the user what the file contains. `cleaned()` removes the names and addresses of the network from the log.

### Password

Without a password, everyone on the network can use these paths. With one, every path except these answers `401` to a browser that hasn't logged in, and `/ws` refuses the connection:

| path | method | content |
|---|---|---|
| `/` | GET | the page, without any values |
| `/api/session` | GET | `password`: there is one, `open`: this browser may use the add-on, `setup`: `0` at the first start, `1` after the notice, `2` when the setup is done |
| `/api/login` | POST | `password`. The answer sets the cookie `session`. |
| `/api/logout` | POST | removes the cookie |

These paths need the login too:

| path | method | content |
|---|---|---|
| `/api/password` | POST | `new`, and `old` if there is a password. An empty `new` removes the password. |
| `/api/setup` | POST | `step`: the new value of `setup` |

The add-on stores a salted hash (PBKDF2 with SHA-256) and one random session, which all browsers share. A new password makes a new session, so it logs out every other browser. After a wrong password, the add-on refuses all passwords for a second.

The connection is plain HTTP. Someone who can read the network traffic can read the password and the session.

If the **Fail safe** button is held during the start, the add-on asks for no password until the next restart. The button shares a pin with the detection of the board, so `bus_task` finds an unknown board, `0x3C`, until the button is released. It looks again every 10 s. `login.cpp` contains all of this.

## Credits

The [ithowifi project](https://github.com/arjenhiemstra/ithowifi) designed the board. The pins, the way to recognize the board, and the partition table come from that project.
