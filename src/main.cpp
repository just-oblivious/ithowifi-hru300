// SPDX-License-Identifier: GPL-3.0-or-later
#include <client.h>
#include <esp_log.h>

namespace {

// Placeholder until the I2C bus is connected: it sends nothing, so the client stays idle.
class NoBus : public hru::Host {
public:
	bool send(const hru::Frame &) override { return false; }
	void onResult(const hru::Result &) override {}
	void onChange(hru::Part) override {}
};

} // namespace

extern "C" void app_main() {
	static NoBus bus;
	static hru::Client client(bus);
	client.tick(0);
	ESP_LOGI("hru300", "protocol library with %u settings", static_cast<unsigned>(hru::settingList().size()));
}
