// SPDX-License-Identifier: GPL-3.0-or-later
#include "emulated_bus.h"

#ifdef HRU_QEMU

#include <atomic>
#include <cstdio>
#include <string>
#include <vector>

#include <esp_log.h>
#include <freertos/FreeRTOS.h>
#include <freertos/task.h>
#include <lwip/sockets.h>

#include "sniffer.h"

namespace emulatedbus {

namespace {

std::atomic<int> peer{-1};

void receive(int socket) {
	std::vector<uint8_t> bytes;
	char data[512];
	int digits = 0, value = 0;
	for (int n; (n = recv(socket, data, sizeof data, 0)) > 0;)
		for (int i = 0; i < n; i++) {
			const char c = data[i];
			if (c == '\n') {
				while (!sniffer::feed(bytes))
					vTaskDelay(1);
				bytes.clear();
				digits = 0;
				continue;
			}
			value = value * 16 + (c <= '9' ? c - '0' : c - 'A' + 10);
			if (++digits % 2 == 0) {
				bytes.push_back(static_cast<uint8_t>(value));
				value = 0;
			}
		}
}

void run(void *) {
	const int server = socket(AF_INET, SOCK_STREAM, 0);
	sockaddr_in address = {};
	address.sin_family = AF_INET;
	address.sin_port = htons(8081);
	bind(server, reinterpret_cast<sockaddr *>(&address), sizeof address);
	listen(server, 1);
	while (true) {
		const int socket = accept(server, nullptr, nullptr);
		if (socket < 0) {
			vTaskDelay(pdMS_TO_TICKS(100));
			continue;
		}
		const int on = 1;
		setsockopt(socket, IPPROTO_TCP, TCP_NODELAY, &on, sizeof on);
		ESP_LOGW("emulatedbus", "connected");
		peer = socket;
		receive(socket);
		peer = -1;
		close(socket);
	}
}

} // namespace

void begin() { xTaskCreatePinnedToCore(run, "emulatedbus", 4096, nullptr, 14, nullptr, 0); }

bool send(std::span<const uint8_t> message) {
	const int socket = peer;
	if (socket < 0)
		return false;
	std::string line;
	for (const uint8_t b : message) {
		char text[3];
		snprintf(text, sizeof text, "%02X", b);
		line += text;
	}
	line += '\n';
	return ::send(socket, line.data(), line.size(), MSG_DONTWAIT) == static_cast<ssize_t>(line.size());
}

} // namespace emulatedbus

#endif
