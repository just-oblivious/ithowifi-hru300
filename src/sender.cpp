// SPDX-License-Identifier: GPL-3.0-or-later
#include "sender.h"

#include <algorithm>

#include <driver/gpio.h>
#include <esp_private/periph_ctrl.h>
#include <esp_rom_gpio.h>
#include <esp_rom_sys.h>
#include <esp_timer.h>
#include <freertos/FreeRTOS.h>
#include <freertos/task.h>
#include <hal/i2c_hal.h>
#include <hal/i2c_ll.h>
#include <soc/gpio_sig_map.h>
#include <soc/soc_caps.h>

#include "emulated_bus.h"
#include "sniffer.h"

// PERIPH_RCC_ATOMIC() declares a variable that not every use needs.
#pragma GCC diagnostic ignored "-Wunused-variable"

namespace sender {

namespace {

constexpr int kPort = 0;
constexpr uint32_t kFrequency = 100000;
constexpr uint32_t kSourceClock = 80000000;
constexpr uint8_t kGlitchFilter = 7;
constexpr int kClockTimeout = 0xFFFFF; // the longest, 13 ms
constexpr int64_t kUsPerByte = 90;
constexpr int64_t kMargin = 5000; // the fan may hold the clock

i2c_hal_context_t hal;
gpio_num_t sdaPin, sclPin;
Counters count = {};

bool isIdle() { return gpio_get_level(sdaPin) && gpio_get_level(sclPin); }

// Puts the peripheral back in its first state. It lets go of both lines and sends nothing.
void reset() {
	PERIPH_RCC_ATOMIC() {
		i2c_ll_reset_register(kPort);
	}
	i2c_hal_master_init(&hal);
	i2c_ll_enable_fifo_mode(hal.dev, true);
	i2c_ll_disable_intr_mask(hal.dev, UINT32_MAX);
	i2c_ll_master_set_filter(hal.dev, kGlitchFilter);
	i2c_ll_set_tout(hal.dev, kClockTimeout);
	PERIPH_RCC_ATOMIC() {
		i2c_hal_set_bus_timing(&hal, kFrequency, I2C_CLK_SRC_DEFAULT, kSourceClock);
	}
}

void command(int index, uint8_t code, uint8_t bytes) {
	i2c_ll_hw_cmd_t c = {};
	c.op_code = code;
	c.byte_num = bytes;
	c.ack_en = code == I2C_LL_CMD_WRITE;
	i2c_ll_master_write_cmd_reg(hal.dev, c, index);
}

[[maybe_unused]] Result transfer(std::span<const uint8_t> message) {
	i2c_ll_txfifo_rst(hal.dev);
	i2c_ll_clear_intr_mask(hal.dev, UINT32_MAX);
	command(0, I2C_LL_CMD_RESTART, 0);
	command(1, I2C_LL_CMD_WRITE, static_cast<uint8_t>(message.size()));
	command(2, I2C_LL_CMD_STOP, 0);
	size_t filled = std::min<size_t>(message.size(), SOC_I2C_FIFO_LEN);
	i2c_ll_write_txfifo(hal.dev, message.data(), static_cast<uint8_t>(filled));

	if (sniffer::isBusy() || !isIdle() || i2c_ll_is_bus_busy(hal.dev))
		return Result::Busy;
	i2c_hal_master_trans_start(&hal);

	const int64_t began = esp_timer_get_time();
	const int64_t limit = began + static_cast<int64_t>(message.size()) * kUsPerByte + kMargin;
	while (true) {
		const uint32_t status = hal.dev->int_raw.val;
		if (status & I2C_LL_INTR_ARBITRATION)
			return Result::Collision;
		if (status & I2C_LL_INTR_NACK)
			return Result::NoAnswer;
		if (status & I2C_LL_INTR_MST_COMPLETE)
			return Result::Sent;
		const int64_t now = esp_timer_get_time();
		if ((status & I2C_LL_INTR_TIMEOUT) || now > limit)
			return Result::Timeout;
		const size_t space = SOC_I2C_FIFO_LEN - hal.dev->status_reg.tx_fifo_cnt;
		if (filled < message.size() && space) {
			const size_t more = std::min(space, message.size() - filled);
			i2c_ll_write_txfifo(hal.dev, message.data() + filled, static_cast<uint8_t>(more));
			filled += more;
		}
		vTaskDelay(1);
	}
}

} // namespace

void begin(gpio_num_t sda, gpio_num_t scl) {
	sdaPin = sda;
	sclPin = scl;
	PERIPH_RCC_ATOMIC() {
		i2c_ll_enable_bus_clock(kPort, true);
		i2c_ll_reset_register(kPort);
		i2c_hal_init(&hal, kPort);
	}
	reset();
	// Release the lines before the pins become outputs. The board has its own pull-up resistors.
	const struct {
		gpio_num_t pin;
		uint32_t out, in;
	} lines[] = {{sda, I2CEXT0_SDA_OUT_IDX, I2CEXT0_SDA_IN_IDX}, {scl, I2CEXT0_SCL_OUT_IDX, I2CEXT0_SCL_IN_IDX}};
	for (const auto &line : lines) {
		gpio_set_level(line.pin, 1);
		gpio_config_t config = {};
		config.pin_bit_mask = 1ULL << line.pin;
		config.mode = GPIO_MODE_INPUT_OUTPUT_OD;
		gpio_config(&config);
		esp_rom_gpio_connect_in_signal(line.pin, line.in, false);
		esp_rom_gpio_connect_out_signal(line.pin, line.out, false, false);
	}
}

Result send(std::span<const uint8_t> message) {
	if (message.empty() || message.size() > 128)
		return Result::Busy;
#ifdef HRU_QEMU
	const Result result = emulatedbus::send(message) ? Result::Sent : Result::Busy;
#else
	const Result result = transfer(message);
#endif
	switch (result) {
	case Result::Sent: count.sent++; return result;
	case Result::Busy: count.busy++; return result;
	case Result::Collision: count.collisions++; break;
	case Result::NoAnswer: count.noAnswer++; break;
	case Result::Timeout: count.timeouts++; break;
	}
	if (result == Result::NoAnswer) // the peripheral still sends the stop condition
		for (int i = 0; i < 20 && !isIdle(); i++)
			esp_rom_delay_us(50);
	reset();
	return result;
}

Counters counters() { return count; }

const char *text(Result result) {
	switch (result) {
	case Result::Sent: return "sent";
	case Result::Busy: return "bus busy";
	case Result::Collision: return "collision";
	case Result::NoAnswer: return "no acknowledgement";
	case Result::Timeout: return "timeout";
	}
	return "";
}

} // namespace sender
