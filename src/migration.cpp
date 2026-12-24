// SPDX-License-Identifier: GPL-3.0-or-later
#include "migration.h"

#include <cJSON.h>
#include <cstdio>
#include <memory>

#include <esp_littlefs.h>
#include <esp_log.h>

namespace {

constexpr const char *kTag = "migration";
constexpr const char *kPath = "/ithowifi";
constexpr size_t kMaxSize = 8192;

std::string textOf(const cJSON *json, const char *name) {
	const char *text = cJSON_GetStringValue(cJSON_GetObjectItemCaseSensitive(json, name));
	return text ? text : "";
}

} // namespace

std::optional<network::Settings> readIthowifiSettings() {
	esp_vfs_littlefs_conf_t config = {};
	config.base_path = kPath;
	config.partition_label = "spiffs";
	config.read_only = true;
	config.format_if_mount_failed = false;
	const esp_err_t result = esp_vfs_littlefs_register(&config);
	if (result != ESP_OK) {
		ESP_LOGW(kTag, "no file system of ithowifi: %s", esp_err_to_name(result));
		return std::nullopt;
	}
	std::string content;
	if (FILE *file = fopen("/ithowifi/wifi.json", "r")) {
		content.resize(kMaxSize);
		content.resize(fread(content.data(), 1, content.size(), file));
		fclose(file);
	}
	esp_vfs_littlefs_unregister(config.partition_label);

	const std::unique_ptr<cJSON, decltype(&cJSON_Delete)> json(cJSON_ParseWithLength(content.data(), content.size()), cJSON_Delete);
	network::Settings s;
	s.ssid = textOf(json.get(), "ssid");
	if (s.ssid.empty()) {
		ESP_LOGW(kTag, "ithowifi has no WiFi settings");
		return std::nullopt;
	}
	s.password = textOf(json.get(), "passwd");
	s.hostname = textOf(json.get(), "hostname");
	s.dhcp = textOf(json.get(), "dhcp") != "off";
	s.address = textOf(json.get(), "ip");
	s.mask = textOf(json.get(), "subnet");
	s.gateway = textOf(json.get(), "gateway");
	s.dns1 = textOf(json.get(), "dns1");
	s.dns2 = textOf(json.get(), "dns2");
	s.apPassword = textOf(json.get(), "appasswd");
	s.migrated = true;
	ESP_LOGW(kTag, "using ithowifi's settings for the network %s", s.ssid.c_str());
	return s;
}
