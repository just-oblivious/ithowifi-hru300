// SPDX-License-Identifier: GPL-3.0-or-later
#include "login.h"

#include <cstdint>

#include <esp_log.h>
#include <esp_random.h>
#include <esp_timer.h>
#include <freertos/FreeRTOS.h>
#include <freertos/semphr.h>
#include <mbedtls/pkcs5.h>

#include "storage.h"

namespace login {

namespace {

constexpr const char *kTag = "login";
constexpr const char *kKey = "login";
constexpr size_t kSalt = 32, kHash = 64, kSession = 32; // characters
constexpr unsigned kRounds = 5000;
constexpr int64_t kPause = 1000000; // microseconds between a wrong password and the next one

// All in hexadecimal. The session is random and stays the same until the password changes, so it survives a restart.
struct Secret {
	std::string salt, hash, session;
} secret;
bool ignored = false;
int64_t wrongAt = -kPause;
SemaphoreHandle_t mutex;

class Lock {
public:
	Lock() { xSemaphoreTake(mutex, portMAX_DELAY); }
	~Lock() { xSemaphoreGive(mutex); }
};

std::string hex(const uint8_t *bytes, size_t size) {
	constexpr char kDigits[] = "0123456789abcdef";
	std::string out;
	for (size_t i = 0; i < size; i++)
		out += {kDigits[bytes[i] >> 4], kDigits[bytes[i] & 15]};
	return out;
}

std::string randomHex(size_t characters) {
	uint8_t bytes[32];
	esp_fill_random(bytes, characters / 2);
	return hex(bytes, characters / 2);
}

// Empty when it fails.
std::string hashOf(const std::string &password, const std::string &salt) {
	uint8_t out[kHash / 2];
	const auto *p = reinterpret_cast<const uint8_t *>(password.data()), *s = reinterpret_cast<const uint8_t *>(salt.data());
	return mbedtls_pkcs5_pbkdf2_hmac_ext(MBEDTLS_MD_SHA256, p, password.size(), s, salt.size(), kRounds, sizeof out, out) ? "" : hex(out, sizeof out);
}

// Takes the same time wherever the first difference is.
bool isSame(std::string_view a, std::string_view b) {
	if (a.size() != b.size() || a.empty())
		return false;
	unsigned difference = 0;
	for (size_t i = 0; i < a.size(); i++)
		difference |= static_cast<unsigned>(a[i] ^ b[i]);
	return !difference;
}

std::string check(const std::string &password) {
	const int64_t now = esp_timer_get_time();
	if (now - wrongAt < kPause)
		return "Wait a second, and then try again.";
	if (password.size() <= kMaxPassword && isSame(hashOf(password, secret.salt), secret.hash))
		return "";
	wrongAt = esp_timer_get_time();
	ESP_LOGW(kTag, "wrong password");
	return "The password is wrong.";
}

} // namespace

void begin(bool ignorePassword) {
	mutex = xSemaphoreCreateMutex();
	ignored = ignorePassword;
	const std::string stored = storage::text(kKey).value_or("");
	if (stored.size() != kSalt + kHash + kSession)
		return;
	secret = {stored.substr(0, kSalt), stored.substr(kSalt, kHash), stored.substr(kSalt + kHash)};
	if (ignored)
		ESP_LOGW(kTag, "started with the button: the page asks for no password until the next restart");
}

bool hasPassword() {
	const Lock lock;
	return !secret.hash.empty();
}

bool isOpen(std::string_view session) {
	const Lock lock;
	return ignored || secret.hash.empty() || isSame(session, secret.session);
}

std::string logIn(const std::string &password, std::string &session) {
	const Lock lock;
	if (!secret.hash.empty())
		if (std::string problem = check(password); !problem.empty())
			return problem;
	session = secret.session;
	return "";
}

std::string change(const std::string &old, const std::string &next, std::string &session) {
	const Lock lock;
	if (!next.empty() && (next.size() < kMinPassword || next.size() > kMaxPassword))
		return "The password has to have 8 to 64 characters.";
	if (!secret.hash.empty() && !ignored)
		if (std::string problem = check(old); !problem.empty())
			return problem;
	Secret made;
	if (next.empty()) {
		storage::remove(kKey);
		if (storage::text(kKey))
			return "The password can't be removed.";
	} else {
		made.salt = randomHex(kSalt);
		made.hash = hashOf(next, made.salt);
		made.session = randomHex(kSession);
		if (made.hash.empty() || !storage::setText(kKey, made.salt + made.hash + made.session))
			return "The password can't be stored.";
	}
	secret = made;
	session = secret.session;
	ESP_LOGW(kTag, "%s", next.empty() ? "password removed" : "new password");
	return "";
}

} // namespace login
