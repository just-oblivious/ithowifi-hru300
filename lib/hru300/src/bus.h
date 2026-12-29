// SPDX-License-Identifier: GPL-3.0-or-later
// Follows the fan's polling of its nodes, to find the moments at which a message from the add-on gets through.
#pragma once

#include "state.h"

namespace hru {

enum class Window : uint8_t {
	Fan,      // a message to the fan: the bus is quiet and the fan isn't waiting for its bridge
	Bridge,   // a message to the bridge: the display has just passed on the fan's request and its answer
	// Reading node 2, 3 or 4: the same, but only right after the fan has left that node. The fan stores an answer at the
	// register of its own last request, also when it isn't waiting for one. The first request to a node is a write of the
	// fan's own values, so there an answer does no harm. Without Duo Zone the fan never leaves node 2, but that request is
	// the same.
	ZoneNode,
};

class BusTracker {
public:
	void onFrame(const Frame &frame, Time at);

	// attempt varies the moment a little, so that retries don't keep meeting the same problem.
	bool isOpen(Window window, uint8_t node, unsigned attempt, Time now) const;

	bool isPolling(Time now) const { return lastPoll_ && now - *lastPoll_ < kPollingStopped; }
	// The fan has asked nothing for longer than it normally pauses. It may be starting again.
	bool isQuiet(Time now) const { return !lastPoll_ || now - *lastPoll_ > kLongestPause; }
	// The fan asks, but its bridge no longer answers. The moments for messages to the bridge then don't come.
	bool isBridgeSilent(Time now) const { return isPolling(now) && now - bridgeSeen_ > kBridgeSilent; }
	// Whether an answer about this node can't be the one that the fan waits for.
	bool isAway(uint8_t node) const { return node_ != node || (!zones_ && !reading_); }
	// The fan pairs or clears remotes and sensors. It then asks the bridge for its list of devices about every second, and
	// otherwise only when it starts. A message to the bridge now can cost the fan an answer.
	bool isPairing(Time now) const { return lastPairing_ && now < *lastPairing_ + kPairingEnds; }

	static constexpr Time kPollingStopped = 4 * kSecond;
	// The longest pause in five hours of recordings was 1.22 s. In simulation, the fan first answers 1.7 s after its start,
	// and first asks after 6.8 s.
	static constexpr Time kLongestPause = 1500 * kMillisecond;
	static constexpr Time kBridgeSilent = 5 * kSecond; // the fan asks something several times each second
	static constexpr Time kPairingEnds = 2 * kSecond;

private:
	std::optional<Time> lastFrame_;
	std::optional<Time> lastPoll_; // the fan's last request
	std::optional<Time> lastPairing_;
	Time bridgeSeen_ = 0; // its last answer, or when the fan started to ask
	bool answered_ = true;
	bool visitStarted_ = false; // the fan's last request is the first one of its visit to the node
	bool reading_ = false;      // its last request is a read
	bool zones_ = false;        // it has polled a zone
	uint8_t node_ = 0;
	uint8_t previousNode_ = 0;
	Time leftAt_ = 0; // when the fan went from previousNode_ to node_
};

} // namespace hru
