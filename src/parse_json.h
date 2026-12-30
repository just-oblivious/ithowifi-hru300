// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <memory>
#include <string>

#include <cJSON.h>

using Json = std::unique_ptr<cJSON, decltype(&cJSON_Delete)>;

// Empty when the text isn't JSON, or when something comes after the JSON. cJSON on its own ignores the rest.
inline Json parseJson(const std::string &text) {
	const char *end = nullptr;
	Json json(cJSON_ParseWithLengthOpts(text.c_str(), text.size() + 1, &end, true), cJSON_Delete); // with the final zero
	if (end != text.c_str() + text.size()) // a zero inside the text ends the JSON for cJSON
		json.reset();
	return json;
}
