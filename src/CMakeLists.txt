idf_component_register(
	SRCS "bus_task.cpp" "control.cpp" "emulated_bus.cpp" "hardware.cpp" "log.cpp" "login.cpp" "main.cpp" "memory.cpp" "migration.cpp" "mqtt.cpp" "network.cpp" "recovery.cpp" "sender.cpp" "sniffer.cpp" "storage.cpp" "web.cpp"
	EMBED_TXTFILES "index.html" # platformio.ini has to list these files too
	REQUIRES app_update bootloader_support driver espcoredump esp_eth esp_event esp_http_server esp_netif esp_timer esp_wifi hal json mbedtls mqtt nvs_flash soc
)
