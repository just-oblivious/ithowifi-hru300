// SPDX-License-Identifier: GPL-3.0-or-later
#include "ip_address.h"

#include <charconv>

std::optional<std::array<uint8_t, 4>> parseIpAddress(std::string_view text) {
	std::array<uint8_t, 4> address{};
	const char *at = text.data(), *const end = at + text.size();
	for (size_t i = 0; i < address.size(); i++) {
		if (i && (at == end || *at++ != '.'))
			return std::nullopt;
		const auto [next, error] = std::from_chars(at, end, address[i]);
		if (error != std::errc() || (*at == '0' && next - at > 1))
			return std::nullopt;
		at = next;
	}
	return at == end ? std::optional(address) : std::nullopt;
}
