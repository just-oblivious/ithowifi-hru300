// SPDX-License-Identifier: GPL-3.0-or-later
#include "log.h"

#include <cstdarg>
#include <cstdio>
#include <deque>

#include <esp_log.h>
#include <freertos/FreeRTOS.h>
#include <freertos/semphr.h>

namespace eventlog {

namespace {

constexpr size_t kLines = 100;
constexpr size_t kLineSize = 200;

SemaphoreHandle_t mutex;
std::deque<std::string> lines;
uint32_t total = 0;

int write(const char *format, va_list arguments) {
	va_list copy;
	va_copy(copy, arguments);
	char text[kLineSize];
	const int size = vsnprintf(text, sizeof text, format, copy);
	va_end(copy);
	if (size > 0 && xSemaphoreTake(mutex, pdMS_TO_TICKS(20))) {
		std::string line(text);
		while (!line.empty() && (line.back() == '\n' || line.back() == '\r'))
			line.pop_back();
		if (!line.empty()) {
			lines.push_back(std::move(line));
			total++;
			if (lines.size() > kLines)
				lines.pop_front();
		}
		xSemaphoreGive(mutex);
	}
	return vprintf(format, arguments);
}

} // namespace

void begin() {
	mutex = xSemaphoreCreateMutex();
	esp_log_set_vprintf(write);
}

std::vector<std::string> since(uint32_t &number, size_t limit) {
	std::vector<std::string> out;
	xSemaphoreTake(mutex, portMAX_DELAY);
	const uint32_t first = total - static_cast<uint32_t>(lines.size());
	number = number > total ? first : std::max(number, first);
	for (; number < total && out.size() < limit; number++)
		out.push_back(lines[number - first]);
	xSemaphoreGive(mutex);
	return out;
}

} // namespace eventlog
