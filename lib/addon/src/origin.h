// SPDX-License-Identifier: GPL-3.0-or-later
// Decides whether a request from a browser may change something. Any website that is open in a browser on the network can
// send requests to the add-on, but the browser then names that website in the Origin header.
#pragma once

#include <string_view>

// host is the Host header and origin the Origin header, which is empty when the client isn't a browser. hostname is the
// add-on's own name. The host has to be an IP address or that name, so that a website can't point its own domain at the
// add-on.
bool isSameOrigin(std::string_view host, std::string_view origin, std::string_view hostname);
