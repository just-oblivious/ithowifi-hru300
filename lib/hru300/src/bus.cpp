// SPDX-License-Identifier: GPL-3.0-or-later
#include "bus.h"

namespace hru {

namespace {

constexpr Time kQuiet = 2 * kMillisecond;
constexpr Time kAnswerLost = 60 * kMillisecond; // the fan's answers come within about 15 ms
// The display drops a message that comes sooner after the fan's request. After about 25 ms the fan's next one comes.
constexpr Time kAfterRequest = 10 * kMillisecond;
constexpr Time kBeforeNext = 22 * kMillisecond;
constexpr Time kStagger = 3 * kMillisecond;
// The fan stays away from a node for at least 0.53 s, and the answer has to come back within that time.
constexpr Time kAfterLeaving = 100 * kMillisecond;

// The display opens learning or clears all devices. This comes just before the fan's first message about it.
bool startsPairing(const Frame &frame) {
	const Bytes d = frame.data();
	return frame.source() == kDisplay && frame.messageClass() == cls::kPairing && d.size() >= 2 && (d[1] == 0xFE || d[1] == 0xEE);
}

bool isAboutPairing(const Rtu &request) {
	if (request.body.size() < 2)
		return false;
	switch (u16(request.body, 0)) {
	case reg::kLearn:
	case reg::kLearnStatus: return node::isZone(request.node);
	case reg::kRemoveNode:
	case reg::kNodeCount:
	case reg::kNodeList: return request.node == node::kBridge;
	default: return false;
	}
}

} // namespace

void BusTracker::onFrame(const Frame &frame, Time at) {
	lastFrame_ = at;
	if (startsPairing(frame))
		lastPairing_ = at;
	const auto rtu = Rtu::parse(frame);
	if (!rtu)
		return;
	if (frame.source() == kFan) {
		if (isAboutPairing(*rtu))
			lastPairing_ = at;
		if (!isPolling(at))
			bridgeSeen_ = at;
		lastPoll_ = at;
		answered_ = false;
		reading_ = rtu->is(Function::Read);
		visitStarted_ = rtu->is(Function::Write) && rtu->body.size() >= 2 && u16(rtu->body, 0) == reg::kFirstPolled;
		zones_ |= rtu->node == node::kLiving || rtu->node == node::kSleeping;
		if (rtu->node != node_) {
			previousNode_ = node_;
			node_ = rtu->node;
			leftAt_ = at;
		}
	} else if (!rtu->is(Function::Report)) {
		bridgeSeen_ = at;
		answered_ |= rtu->node == node_;
	}
}

bool BusTracker::isOpen(Window window, uint8_t node, unsigned attempt, Time now) const {
	if (lastFrame_ && now - *lastFrame_ < kQuiet)
		return false;
	if (window == Window::Fan)
		return !lastPoll_ || answered_ || now - *lastPoll_ > kAnswerLost;
	if (!isPolling(now) || !answered_)
		return false;
	const Time since = now - *lastPoll_;
	if (since < kAfterRequest + attempt % 3 * kStagger || since > kBeforeNext)
		return false;
	if (!zones_ && node_ == node)
		return visitStarted_;
	return window == Window::Bridge || (previousNode_ == node && node_ != node && now - leftAt_ <= kAfterLeaving);
}

} // namespace hru
