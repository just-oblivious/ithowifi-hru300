// SPDX-License-Identifier: GPL-3.0-or-later
#include "memory.h"

#include <atomic>
#include <cstdlib>
#include <new>

#include <esp_heap_caps.h>
#include <esp_timer.h>
#include <freertos/FreeRTOS.h>
#include <freertos/task.h>

namespace memory {

namespace {

constexpr size_t kReserve = 24 * 1024;
constexpr size_t kBlock = 8 * 1024; // in one piece, for a copy of the state
// Clients that stop halfway each hold up the web server for up to 6 s, and with it the memory of all data that has come in.
constexpr int64_t kLongest = 30 * 1000000LL;
std::atomic<TaskHandle_t> impatient{nullptr};
constexpr int64_t kSameWait = 100000; // the task tries again every 10 ms, so a longer gap means that it went on in between

// C++ calls this when an allocation fails, and then tries again. When that takes too long, a restart is the only way out.
void wait() {
	// For each task. During a flood, short waits of several tasks would otherwise count as one long one.
	thread_local int64_t since = 0, last = -kSameWait;
	const int64_t now = esp_timer_get_time();
	if (now - last > kSameWait)
		since = now;
	last = now;
	if (now - since > kLongest || xTaskGetCurrentTaskHandle() == impatient)
		abort();
	vTaskDelay(pdMS_TO_TICKS(10));
}

} // namespace

void begin() { std::set_new_handler(wait); }

void neverWait() { impatient = xTaskGetCurrentTaskHandle(); }

bool isLow() {
	static std::atomic<int64_t> since{0}; // 0 while there is enough
	if (heap_caps_get_free_size(MALLOC_CAP_8BIT) >= kReserve && heap_caps_get_largest_free_block(MALLOC_CAP_8BIT) >= kBlock) {
		since = 0;
		return false;
	}
	const int64_t now = esp_timer_get_time();
	int64_t start = 0;
	if (since.compare_exchange_strong(start, now))
		return true;
	return now - start < kLongest;
}

} // namespace memory
