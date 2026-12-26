// SPDX-License-Identifier: GPL-3.0-or-later
#include "dns_answer.h"

namespace {

constexpr size_t kHeader = 12;
constexpr size_t kMaxName = 255, kMaxLabel = 63;
constexpr uint8_t kIPv4 = 1, kAny = 255, kInternet = 1; // types and class, whose high byte is 0

} // namespace

std::vector<uint8_t> answerDns(std::span<const uint8_t> query, const std::array<uint8_t, 4> &address) {
	if (query.size() < kHeader || query.size() > kMaxDnsQuery)
		return {};
	const bool isQuestion = !(query[2] & 0x80), isStandard = !(query[2] & 0x78);
	if (!isQuestion || !isStandard || query[4] || query[5] != 1) // everyone asks one question at a time
		return {};
	size_t at = kHeader;
	while (at < query.size() && query[at]) {
		if (query[at] > kMaxLabel || at - kHeader > kMaxName)
			return {};
		at += query[at] + 1u;
	}
	const size_t end = at + 5; // the end of the name, the type, and the class
	if (end > query.size())
		return {};
	const uint8_t type = query[at + 2];
	const bool isInternet = !query[at + 3] && query[at + 4] == kInternet;
	const bool hasRecord = isInternet && !query[at + 1] && (type == kIPv4 || type == kAny);

	// The question goes back without what may follow it.
	std::vector<uint8_t> out(query.begin(), query.begin() + static_cast<std::ptrdiff_t>(end));
	out[2] = static_cast<uint8_t>(0x84 | (query[2] & 0x01)); // an answer with authority. The last bit has to come back.
	out[3] = 0;
	out[6] = 0;
	out[7] = hasRecord;
	for (size_t i = 8; i < kHeader; i++)
		out[i] = 0;
	if (hasRecord) {
		// The name of the question, an IPv4 address, not to be remembered, and four bytes long.
		for (uint8_t b : {0xC0, 0x0C, 0, 1, 0, 1, 0, 0, 0, 0, 0, 4})
			out.push_back(b);
		out.insert(out.end(), address.begin(), address.end());
	}
	return out;
}
