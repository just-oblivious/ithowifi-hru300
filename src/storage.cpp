// SPDX-License-Identifier: GPL-3.0-or-later
#include "storage.h"

#include <algorithm>
#include <vector>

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

bool removeAllExcept(std::initializer_list<std::string_view> keys) {
	if (!handle)
		return false;
	std::vector<std::string> found;
	nvs_iterator_t it = nullptr;
	esp_err_t result = nvs_entry_find_in_handle(handle, NVS_TYPE_ANY, &it);
	for (; result == ESP_OK; result = nvs_entry_next(&it)) {
		nvs_entry_info_t info;
		if (nvs_entry_info(it, &info) == ESP_OK && std::ranges::find(keys, std::string_view(info.key)) == keys.end())
			found.push_back(info.key);
	}
	nvs_release_iterator(it);
	bool all = result == ESP_ERR_NVS_NOT_FOUND; // the end of the list
	for (const std::string &key : found)
		all = nvs_erase_key(handle, key.c_str()) == ESP_OK && all;
	return commit(ESP_OK) && all;
}

} // namespace storage
