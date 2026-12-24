// SPDX-License-Identifier: GPL-3.0-or-later
// Turns samples of the two I2C lines into the bytes of one message. The caller has seen a start condition and then calls
// sample() as often as it can. Everything is inlined, because the sniffer runs this in an interrupt from RAM.
#pragma once

#include <cstddef>
#include <cstdint>

#define I2C_DECODER_INLINE __attribute__((always_inline)) inline

class I2cDecoder {
public:
	enum class Event : uint8_t {
		None,
		Edge, // the clock line changed
		Stop,
		Start, // another start condition: this message is over and the next one begins
	};

	// Begins a message after a start condition, with the clock still high.
	I2C_DECODER_INLINE void begin(uint8_t *buffer, size_t capacity) {
		buffer_ = buffer;
		capacity_ = capacity;
		size_ = 0;
		bits_ = 0;
		shift_ = 0;
		nacks_ = 0;
		scl_ = true;
		sda_ = false;
	}

	I2C_DECODER_INLINE Event sample(bool sda, bool scl) {
		Event event = Event::None;
		if (scl != scl_) {
			event = Event::Edge;
			if (scl)
				clockBit(sda);
		} else if (scl && sda != sda_) {
			// The clock pulse before a stop or a start isn't a bit.
			event = sda ? Event::Stop : Event::Start;
		}
		scl_ = scl;
		sda_ = sda;
		return event;
	}

	I2C_DECODER_INLINE size_t size() const { return size_; }
	// Whether the message ended after a whole byte. The last clock pulse belongs to the stop condition.
	I2C_DECODER_INLINE bool isWhole() const { return size_ > 0 && size_ <= capacity_ && bits_ == 1; }
	I2C_DECODER_INLINE uint8_t nacks() const { return nacks_; }

private:
	I2C_DECODER_INLINE void clockBit(bool sda) {
		if (bits_ < 8) {
			shift_ = static_cast<uint8_t>(shift_ << 1 | sda);
			bits_++;
			return;
		}
		if (size_ < capacity_)
			buffer_[size_] = shift_;
		size_++;
		nacks_ = static_cast<uint8_t>(nacks_ + (sda && nacks_ < 0xFF));
		bits_ = 0;
	}

	uint8_t *buffer_ = nullptr;
	size_t capacity_ = 0;
	size_t size_ = 0;
	uint8_t bits_ = 0;
	uint8_t shift_ = 0;
	uint8_t nacks_ = 0;
	bool scl_ = true;
	bool sda_ = false;
};
