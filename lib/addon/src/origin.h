// SPDX-License-Identifier: GPL-3.0-or-later
// Decides whether a request from a browser may change something. Any website that is open in a browser on the network can
// send requests to the add-on, but the browser then names that website in the Origin header.
#pragma once

#include <optional>
#include <string>
#include <string_view>

// The endings that routers give to the names of the devices on a network. Nobody can register a public domain that ends in one
// of these.
inline constexpr std::string_view kDefaultDomains = "home home.arpa internal lan localdomain";

// Reads a list of domains with spaces or commas between them. The result is in lower case with one space between them. Nothing
// if one of them isn't valid or the list is too long.
std::optional<std::string> parseDomains(std::string_view text);

// Whether the Host header names the add-on: with an IP address, with its hostname alone or below .local, with its hostname below
// one of the domains, or with one of the domains itself. The domains come from parseDomains(). A website could otherwise point
// its own domain at the add-on.
bool isOwnHost(std::string_view host, std::string_view hostname, std::string_view domains);

// Whether a request comes from the add-on's own page. origin is the Origin header, which is empty when the client isn't a browser.
bool isSameOrigin(std::string_view host, std::string_view origin, std::string_view hostname, std::string_view domains);
