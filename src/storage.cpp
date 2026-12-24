// SPDX-License-Identifier: GPL-3.0-or-later
#include "storage.h"

#include <esp_log.h>
#include <nvs.h>
#include <nvs_flash.h>

namespace storage {

namespace {

constexpr const char *kTag = "storage";
nvs_handle_t handle = 0;

bool commit(esp_err_t result) {
	if (result == ESP_OK)
		result = nvs_commit(handle);
	if (result != ESP_OK)
		ESP_LOGE(kTag, "can't store a value: %s", esp_err_to_name(result));
	return result == ESP_OK;
}

} // namespace

void begin() {
	// Examples erase the partition when this fails. That would destroy ithowifi's values, so go on without storage.
	esp_err_t result = nvs_flash_init();
	if (result == ESP_OK)
		result = nvs_open("hru300", NVS_READWRITE, &handle);
	if (result != ESP_OK) {
		handle = 0;
		ESP_LOGE(kTag, "not available: %s", esp_err_to_name(result));
	}
}

std::optional<std::string> text(const char *key) {
	size_t size = 0;
	if (!handle || nvs_get_str(handle, key, nullptr, &size) != ESP_OK)
		return std::nullopt;
	std::string value(size, '\0');
	if (nvs_get_str(handle, key, value.data(), &size) != ESP_OK)
		return std::nullopt;
	value.resize(size - 1);
	return value;
}

bool setText(const char *key, const std::string &value) { return handle && commit(nvs_set_str(handle, key, value.c_str())); }

std::optional<uint32_t> number(const char *key) {
	uint32_t value = 0;
	return handle && nvs_get_u32(handle, key, &value) == ESP_OK ? std::optional(value) : std::nullopt;
}

bool setNumber(const char *key, uint32_t value) { return handle && commit(nvs_set_u32(handle, key, value)); }

void remove(const char *key) {
	if (handle && nvs_erase_key(handle, key) == ESP_OK)
		nvs_commit(handle);
}

} // namespace storage
