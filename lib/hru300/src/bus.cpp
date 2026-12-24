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

} // namespace

void BusTracker::onFrame(const Frame &frame, Time at) {
	lastFrame_ = at;
	const auto rtu = Rtu::parse(frame);
	if (!rtu)
		return;
	if (frame.source() == kFan) {
		lastPoll_ = at;
		answered_ = false;
		if (rtu->node != node_) {
			previousNode_ = node_;
			node_ = rtu->node;
			leftAt_ = at;
		}
	} else if (rtu->node == node_ && !rtu->is(Function::Report)) {
		answered_ = true;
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
	return window == Window::Bridge || (previousNode_ == node && node_ != node && now - leftAt_ <= kAfterLeaving);
}

} // namespace hru
