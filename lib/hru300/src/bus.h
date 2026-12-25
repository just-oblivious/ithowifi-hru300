// SPDX-License-Identifier: GPL-3.0-or-later
// Follows the fan's polling of its nodes, to find the moments at which a message from the add-on gets through.
#pragma once

#include "state.h"

namespace hru {

enum class Window : uint8_t {
	Fan,      // a message to the fan: the bus is quiet and the fan isn't waiting for its bridge
	Bridge,   // a message to the bridge: the display has just passed on the fan's request and its answer
	ZoneNode, // reading node 2, 3 or 4: the same, but only right after the fan has left that node
};

class BusTracker {
public:
	void onFrame(const Frame &frame, Time at);

	// attempt varies the moment a little, so that retries don't keep meeting the same problem.
	bool isOpen(Window window, uint8_t node, unsigned attempt, Time now) const;

	bool isPolling(Time now) const { return lastPoll_ && now - *lastPoll_ < kPollingStopped; }
	uint8_t polledNode() const { return node_; }
	// The fan pairs or clears remotes and sensors. It then asks the bridge for its list of devices about every second, and
	// otherwise only when it starts. A message to the bridge now can cost the fan an answer.
	bool isPairing(Time now) const { return lastPairing_ && now < *lastPairing_ + kPairingEnds; }

	static constexpr Time kPollingStopped = 4 * kSecond;
	static constexpr Time kPairingEnds = 2 * kSecond;

private:
	std::optional<Time> lastFrame_;
	std::optional<Time> lastPoll_; // the fan's last request
	std::optional<Time> lastPairing_;
	bool answered_ = true;
	uint8_t node_ = 0;
	uint8_t previousNode_ = 0;
	Time leftAt_ = 0; // when the fan went from previousNode_ to node_
};

} // namespace hru
