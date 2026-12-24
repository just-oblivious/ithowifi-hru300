// SPDX-License-Identifier: GPL-3.0-or-later
#include "hardware.h"

#include <driver/gpio.h>
#include <esp_rom_sys.h>
#include <freertos/FreeRTOS.h>
#include <freertos/task.h>

namespace hardware {

namespace {

constexpr gpio_num_t kNetworkLed = GPIO_NUM_17; // on when low
constexpr gpio_num_t kStatusLed = GPIO_NUM_16;
constexpr gpio_num_t kFailSafe = GPIO_NUM_32;
constexpr gpio_num_t kIdPins[] = {GPIO_NUM_25, GPIO_NUM_26, GPIO_NUM_32, GPIO_NUM_33, GPIO_NUM_21, GPIO_NUM_22}; // the highest bit first
#ifdef HRU_QEMU
constexpr uint8_t kSnifferBoard = 0; // the emulator's pins are low, and the code for the bus has to run there too
#else
constexpr uint8_t kSnifferBoard = 0x34;
#endif

void input(gpio_num_t pin, gpio_pulldown_t pulldown) {
	gpio_config_t config = {};
	config.pin_bit_mask = 1ULL << pin;
	config.mode = GPIO_MODE_INPUT;
	config.pull_down_en = pulldown;
	gpio_config(&config);
}

void output(gpio_num_t pin, int level) {
	gpio_set_level(pin, level);
	gpio_config_t config = {};
	config.pin_bit_mask = 1ULL << pin;
	config.mode = GPIO_MODE_OUTPUT;
	gpio_config(&config);
}

} // namespace

void begin() {
	output(kNetworkLed, 1);
	output(kStatusLed, 0);
	input(kFailSafe, GPIO_PULLDOWN_DISABLE);
}

uint8_t detect() {
	// The pull-downs empty the pins that aren't connected to anything.
	for (gpio_num_t pin : kIdPins)
		input(pin, GPIO_PULLDOWN_ENABLE);
	vTaskDelay(pdMS_TO_TICKS(50));
	for (gpio_num_t pin : kIdPins)
		input(pin, GPIO_PULLDOWN_DISABLE);
	vTaskDelay(pdMS_TO_TICKS(50));
	uint8_t id = 0;
	for (gpio_num_t pin : kIdPins)
		id = static_cast<uint8_t>(id << 1 | gpio_get_level(pin));
	// On the supported board the first two are lines of the I2C bus, which are low now and then. So look for a while.
	for (int i = 0; i < 1000; i++) {
		id = static_cast<uint8_t>(id | gpio_get_level(kIdPins[0]) << 5 | gpio_get_level(kIdPins[1]) << 4);
		esp_rom_delay_us(20);
	}
	return id;
}

bool isSupported(uint8_t id) { return id == kSnifferBoard; }

bool isFailSafe() {
	for (int i = 0; i < 20; i++) {
		if (!gpio_get_level(kFailSafe))
			return false;
		vTaskDelay(pdMS_TO_TICKS(10));
	}
	return true;
}

void showNetwork(bool connected) { gpio_set_level(kNetworkLed, !connected); }

} // namespace hardware
