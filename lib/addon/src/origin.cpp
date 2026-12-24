// SPDX-License-Identifier: GPL-3.0-or-later
#include "origin.h"

#include <algorithm>

namespace {

std::string_view withoutPort(std::string_view host) {
	if (host.starts_with('[')) // an IPv6 address
		return host.substr(0, host.find(']') + 1);
	return host.substr(0, host.find(':'));
}

bool isAddress(std::string_view host) {
	return host.starts_with('[') || (!host.empty() && std::ranges::all_of(host, [](char c) { return c == '.' || (c >= '0' && c <= '9'); }));
}

char lower(char c) { return c >= 'A' && c <= 'Z' ? static_cast<char>(c + 32) : c; }

bool equal(std::string_view a, std::string_view b) {
	return std::ranges::equal(a, b, [](char x, char y) { return lower(x) == lower(y); });
}

} // namespace

bool isSameOrigin(std::string_view host, std::string_view origin, std::string_view hostname) {
	const std::string_view name = withoutPort(host);
	if (!isAddress(name) && !equal(name.substr(0, name.find('.')), hostname))
		return false;
	if (origin.empty())
		return true;
	constexpr std::string_view scheme = "http://";
	return origin.starts_with(scheme) && equal(origin.substr(scheme.size()), host);
}
