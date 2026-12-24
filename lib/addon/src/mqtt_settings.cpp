// SPDX-License-Identifier: GPL-3.0-or-later
#include "mqtt_settings.h"

#include <algorithm>
#include <string_view>

namespace {

bool isPrintable(std::string_view text) {
	return std::ranges::all_of(text, [](char c) { return static_cast<unsigned char>(c) >= 0x20 && c != 0x7F; });
}

bool isTopic(std::string_view text) {
	return text.size() <= 64 && isPrintable(text) && text.find_first_of("+#") == text.npos && !text.starts_with('/') && !text.ends_with('/') &&
		!text.starts_with('$') && text.find("//") == text.npos;
}

} // namespace

std::string findProblem(const MqttSettings &s) {
	if (s.host.size() > 128 || !isPrintable(s.host) || s.host.find_first_of(" /[]") != s.host.npos)
		return "Enter the broker as a name or an address, without mqtt:// and without a port.";
	if (!s.port)
		return "The port has to be between 1 and 65535.";
	if (s.username.size() > 128 || s.password.size() > 256 || !isPrintable(s.username))
		return "The username or the password is too long, or has characters that aren't allowed.";
	if (s.username.empty() && !s.password.empty())
		return "A password needs a username.";
	if (s.base.empty() || !isTopic(s.base))
		return "The base topic can't be used.";
	if (!isTopic(s.discoveryPrefix))
		return "The discovery prefix can't be used.";
	return "";
}
