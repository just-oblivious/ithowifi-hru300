// SPDX-License-Identifier: GPL-3.0-or-later
#include "origin.h"

#include <algorithm>
#include <iterator>

namespace {

constexpr size_t kMaxDomains = 200; // characters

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

// Whether the name is the hostname, a dot, and the domain.
bool isBelow(std::string_view name, std::string_view hostname, std::string_view domain) {
	return name.size() == hostname.size() + 1 + domain.size() && equal(name.substr(0, hostname.size()), hostname) && name[hostname.size()] == '.' &&
		equal(name.substr(hostname.size() + 1), domain);
}

// Takes the text up to the next separator off the front.
std::string_view takePart(std::string_view &text, std::string_view separators) {
	const size_t end = text.find_first_of(separators);
	const std::string_view part = text.substr(0, end);
	text.remove_prefix(end == std::string_view::npos ? text.size() : end + 1);
	return part;
}

bool isDomain(std::string_view domain) {
	if (domain.empty() || domain.ends_with('.'))
		return false;
	while (!domain.empty()) {
		const std::string_view label = takePart(domain, ".");
		if (label.empty() || label.size() > 63 || label.starts_with('-') || label.ends_with('-') ||
			!std::ranges::all_of(label, [](char c) { return c == '-' || (c >= '0' && c <= '9') || (lower(c) >= 'a' && lower(c) <= 'z'); }))
			return false;
	}
	return true;
}

} // namespace

std::optional<std::string> parseDomains(std::string_view text) {
	std::string out;
	while (!text.empty()) {
		std::string_view domain = takePart(text, " ,\t\r\n");
		if (domain.empty())
			continue;
		if (domain.starts_with('.')) // some people write .lan
			domain.remove_prefix(1);
		if (!isDomain(domain))
			return std::nullopt;
		if (!out.empty())
			out += ' ';
		std::ranges::transform(domain, std::back_inserter(out), lower);
	}
	return out.size() <= kMaxDomains ? std::optional(out) : std::nullopt;
}

bool isOwnHost(std::string_view host, std::string_view hostname, std::string_view domains) {
	std::string_view name = withoutPort(host);
	if (name.ends_with('.')) // the full form of a name
		name.remove_suffix(1);
	if (name.empty())
		return false;
	if (isAddress(name) || equal(name, hostname) || isBelow(name, hostname, "local"))
		return true;
	while (!domains.empty())
		if (const std::string_view domain = takePart(domains, " "); equal(name, domain) || isBelow(name, hostname, domain))
			return true;
	return false;
}

bool isSameOrigin(std::string_view host, std::string_view origin, std::string_view hostname, std::string_view domains) {
	if (!isOwnHost(host, hostname, domains))
		return false;
	if (origin.empty())
		return true;
	constexpr std::string_view scheme = "http://";
	return origin.starts_with(scheme) && equal(origin.substr(scheme.size()), host);
}
