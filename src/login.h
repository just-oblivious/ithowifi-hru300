// SPDX-License-Identifier: GPL-3.0-or-later
// The optional password of the page.
#pragma once

#include <string>
#include <string_view>

namespace login {

constexpr size_t kMinPassword = 8, kMaxPassword = 64;

// With ignorePassword everyone gets in until the next restart, so that a forgotten password isn't the end.
void begin(bool ignorePassword);

bool hasPassword();
// Whether this session may use the add-on. Always true without a password.
bool isOpen(std::string_view session);

// These return what is wrong, or empty when it worked. The session is then for the cookie of the browser.
std::string logIn(const std::string &password, std::string &session);
// An empty new password removes it. A change ends all other sessions.
std::string change(const std::string &old, const std::string &next, std::string &session);

} // namespace login
