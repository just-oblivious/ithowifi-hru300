// SPDX-License-Identifier: GPL-3.0-or-later
// Keeps the first messages after the start in one block of memory, until it is full. One task may add while another reads.
#pragma once

#include <atomic>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <span>

class MessageBuffer {
public:
	struct Message {
		uint32_t milliseconds;
		bool valid;
		std::span<const uint8_t> bytes;
	};

	MessageBuffer(uint8_t *memory, size_t capacity) : memory_(memory), capacity_(capacity) {}

	// False when the message doesn't fit. After that nothing fits any more, so that the messages stay without a gap.
	bool add(uint32_t milliseconds, bool valid, std::span<const uint8_t> bytes) {
		const size_t at = size_.load(std::memory_order_relaxed);
		if (full_ || bytes.size() > UINT8_MAX || capacity_ - at < kHead + bytes.size()) {
			full_ = true;
			return false;
		}
		memcpy(memory_ + at, &milliseconds, sizeof milliseconds);
		memory_[at + 4] = valid;
		memory_[at + 5] = static_cast<uint8_t>(bytes.size());
		if (!bytes.empty())
			memcpy(memory_ + at + kHead, bytes.data(), bytes.size());
		size_.store(at + kHead + bytes.size(), std::memory_order_release);
		return true;
	}

	// Reads the message at a position and moves the position to the next one. Start at 0. False at the end.
	bool next(size_t &position, Message &message) const {
		if (position >= size_.load(std::memory_order_acquire))
			return false;
		const uint8_t *p = memory_ + position;
		memcpy(&message.milliseconds, p, sizeof message.milliseconds);
		message.valid = p[4];
		message.bytes = {p + kHead, p[5]};
		position += kHead + p[5];
		return true;
	}

	bool isFull() const { return full_; }

private:
	static constexpr size_t kHead = 6;

	uint8_t *memory_;
	size_t capacity_;
	std::atomic<size_t> size_{0};
	std::atomic<bool> full_{false};
};
