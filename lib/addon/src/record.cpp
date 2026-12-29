// SPDX-License-Identifier: GPL-3.0-or-later
#include "record.h"

std::string packRecord(const Record &record) {
	std::string text;
	for (const auto &[name, value] : record) {
		text.append(name).append("=");
		for (const char c : value)
			text.append(c == '\n' ? "\\n" : c == '\\' ? "\\\\" : std::string_view(&c, 1));
		text.push_back('\n');
	}
	return text;
}

Record unpackRecord(std::string_view text) {
	Record record;
	for (size_t end; (end = text.find('\n')) != text.npos; text.remove_prefix(end + 1)) {
		const std::string_view line = text.substr(0, end);
		const size_t equals = line.find('=');
		if (equals == line.npos)
			continue;
		std::string value;
		for (size_t i = equals + 1; i < line.size(); i++) {
			const bool escaped = line[i] == '\\' && i + 1 < line.size();
			i += escaped;
			value.push_back(escaped && line[i] == 'n' ? '\n' : line[i]);
		}
		record.emplace(line.substr(0, equals), std::move(value));
	}
	return record;
}
