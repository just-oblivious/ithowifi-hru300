// SPDX-License-Identifier: GPL-3.0-or-later
#include "jobs.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <utility>

namespace hru::jobs {

namespace {

constexpr Time kRepeatAfter = 1 * kSecond; // messages that the fan doesn't confirm are sent twice
constexpr uint8_t kPollTries = 4;          // the next poll tries again anyway
constexpr uint8_t kFirstRemote = 5, kLastRemote = 30;

Step ask(Frame frame, uint8_t tries = 10) {
	Exchange e;
	e.frame = frame;
	e.tries = tries;
	return Step::send(e);
}

Step tell(Frame frame) {
	Exchange e;
	e.frame = frame;
	e.expectsReply = false;
	return Step::send(e);
}

Step askBridge(Frame frame, Window window = Window::Bridge, uint8_t tries = 8) {
	Exchange e;
	e.frame = frame;
	e.window = window;
	e.tries = tries;
	return Step::send(e);
}

constexpr uint16_t kZoneRegisters = reg::kTimer - reg::kDemand + 1;

Step askZone(uint8_t node) { return askBridge(readRegisters(node, reg::kDemand, kZoneRegisters), Window::ZoneNode); }

// The registers in the bridge's answer to a read. Empty for an exception or no answer.
Bytes registersIn(const Frame *reply) {
	if (!reply)
		return {};
	const auto rtu = Rtu::parse(*reply);
	return rtu && rtu->is(Function::Read) ? rtu->body.subspan(1) : Bytes();
}

bool isAccepted(const Frame *reply) {
	if (!reply)
		return false;
	const auto rtu = Rtu::parse(*reply);
	return rtu && rtu->is(Function::Write);
}

Step noReply() { return Step::finish(Outcome::NotConfirmed, Reason::NoReply); }

class Read : public Job {
public:
	explicit Read(Frame query) : query_(query) {}
	Step next(Client &, const Frame *reply) override {
		if (asked_)
			return reply ? Step::finish() : noReply();
		asked_ = true;
		return ask(query_, kPollTries);
	}

private:
	Frame query_;
	bool asked_ = false;
};

class Inject : public Job {
public:
	explicit Inject(Frame frame) : frame_(frame) {}
	Step next(Client &, const Frame *reply) override {
		const auto rtu = Rtu::parse(frame_);
		const bool toFan = frame_.dest() == kFan;
		const bool answered = !toFan || frame_.type() == static_cast<uint8_t>(Type::Query); // the fan confirms no changes
		if (asked_)
			return !reply ? noReply() : Step::finish(answered ? Outcome::Done : Outcome::Sent);
		asked_ = true;
		Exchange e;
		e.frame = frame_;
		// An answer about a zone at another moment can overwrite a setting of the fan.
		e.window = toFan ? Window::Fan : rtu->is(Function::Read) && node::isZone(rtu->node) ? Window::ZoneNode : Window::Bridge;
		e.tries = 1;
		e.expectsReply = answered;
		return Step::send(e);
	}

private:
	Frame frame_;
	bool asked_ = false;
};

class ForwardMode : public Job {
public:
	ForwardMode(uint8_t node, uint16_t word) : node_(node), word_(word) {}
	Step next(Client &client, const Frame *reply) override {
		if (sent_ && !reply) {
			client.forwardLater(node_);
			return noReply();
		}
		if (sent_ || client.state().zone(node_).modeWord != word_ || client.state().inSetup())
			return Step::finish(Outcome::Sent);
		sent_ = true;
		const Register mode[] = {{reg::kMode, word_}};
		return tell(reportRegisters(node_, mode));
	}

private:
	uint8_t node_;
	uint16_t word_;
	bool sent_ = false;
};

class ReadZone : public Job {
public:
	explicit ReadZone(uint8_t node) : node_(node) {}
	Step next(Client &client, const Frame *reply) override {
		if (!asked_) {
			asked_ = true;
			return askZone(node_);
		}
		const Bytes registers = registersIn(reply);
		if (registers.empty())
			return noReply();
		client.onZoneRead(node_, registers);
		return Step::finish();
	}

private:
	uint8_t node_;
	bool asked_ = false;
};

// Tries again to give the bridge a mode that the fan already has.
class RepeatBridgeMode : public Job {
public:
	RepeatBridgeMode(uint8_t node, uint16_t word, uint16_t before) : node_(node), word_(word), before_(before) {}
	Step next(Client &client, const Frame *reply) override {
		const Zone &zone = client.state().zone(node_);
		if (zone.modeWord != word_ || zone.confirmed || client.state().inSetup())
			return Step::finish();
		if (!asked_) {
			asked_ = true;
			return askBridge(writeRegister(node_, reg::kMode, word_));
		}
		if (!isAccepted(reply))
			return noReply();
		client.onModeSent(node_, word_, before_, true, zone.via);
		return Step::finish();
	}

private:
	uint8_t node_;
	uint16_t word_, before_;
	bool asked_ = false;
};

// The bridge gets a new mode first, because the fan and the bridge compare notes. The fan gets the same word.
class SetMode : public Job {
public:
	SetMode(uint8_t node, ModeCode mode, uint8_t minutes, Via via) : node_(node), mode_(mode), minutes_(minutes), via_(via) {}

	Step next(Client &client, const Frame *reply) override {
		switch (stage_) {
		case Stage::Start:
			stage_ = Stage::Read;
			return askZone(node_);
		case Stage::Read: {
			const Bytes registers = registersIn(reply);
			if (registers.empty())
				return noReply();
			before_ = u16(registers, 2 * (reg::kMode - reg::kDemand));
			const uint16_t oldTimer = u16(registers, 2 * (reg::kTimer - reg::kDemand));
			word_ = static_cast<uint16_t>(((before_ >> 8) + 1) << 8 | static_cast<uint8_t>(mode_));
			// The bridge may lack the last mode that the add-on sent. The fan ignores a word that it already has.
			if (client.state().zone(node_).modeWord == word_)
				word_ = static_cast<uint16_t>(word_ + 0x100);
			seen_ = client.state().zone(node_).modeWord;
			if (node_ != node::kHouse && oldTimer != minutes_) {
				stage_ = Stage::Timer;
				return askBridge(writeRegister(node_, reg::kTimer, minutes_));
			}
			return writeMode();
		}
		case Stage::Timer:
			if (!isAccepted(reply) && minutes_)
				return noReply();
			return writeMode();
		case Stage::Mode:
			confirmed_ = isAccepted(reply);
			if (client.state().zone(node_).modeWord != seen_ || client.state().inSetup())
				return Step::finish(Outcome::NotConfirmed, Reason::Unchanged); // a remote was faster
			client.onModeSent(node_, word_, before_, confirmed_, via_);
			stage_ = Stage::Sent;
			return tellFan();
		case Stage::Sent:
			if (node_ != node::kHouse && minutes_) { // the bridge counts down
				client.edit().zone(node_).timer = minutes_;
				client.changed(Part::Zones);
			}
			onTold(client, reply);
			stage_ = Stage::Again;
			return Step::wait(kRepeatAfter);
		case Stage::Again:
			stage_ = Stage::End;
			if (client.state().zone(node_).modeWord == word_)
				return tellFan();
			break;
		case Stage::End:
			onTold(client, reply);
			// If the fan refuses a mode, it gives the bridge another one.
			stage_ = Stage::Check;
			return askZone(node_);
		case Stage::Check:
			if (const Bytes registers = registersIn(reply); !registers.empty())
				client.onZoneRead(node_, registers);
			break;
		}
		if (client.state().zone(node_).mode() != mode_) // the fan refused it, or a remote was faster
			return Step::finish(Outcome::NotConfirmed, Reason::Unchanged);
		return confirmed_ && told_ ? Step::finish() : noReply();
	}

private:
	enum class Stage : uint8_t { Start, Read, Timer, Mode, Sent, Again, End, Check };

	Step writeMode() {
		stage_ = Stage::Mode;
		return askBridge(writeRegister(node_, reg::kMode, word_));
	}

	Step tellFan() {
		const Register registers[] = {{reg::kMode, word_}, {reg::kTimer, minutes_}};
		const bool withTimer = node_ == node::kHouse && minutes_;
		return tell(reportRegisters(node_, std::span(registers).first(withTimer ? 2 : 1)));
	}

	// Without a reply, the message never went out.
	void onTold(Client &client, const Frame *reply) {
		if (!reply || told_)
			return;
		told_ = true;
		if (node_ == node::kHouse && minutes_ && client.state().zone(node_).modeWord == word_) { // the fan counts down
			client.onHouseTimer(minutes_);
			client.changed(Part::Zones);
		}
	}

	uint8_t node_;
	ModeCode mode_;
	uint8_t minutes_;
	Via via_;
	Stage stage_ = Stage::Start;
	uint16_t before_ = 0, word_ = 0;
	std::optional<uint16_t> seen_;
	bool confirmed_ = false;
	bool told_ = false; // the fan
};

// Only the fan takes a demand. The bridge refuses to store one.
class SetDemand : public Job {
public:
	SetDemand(uint8_t node, std::optional<uint8_t> percent, Via via) : node_(node), percent_(percent), via_(via) {}
	Step next(Client &client, const Frame *reply) override {
		const bool inSetup = client.state().inSetup();
		switch (stage_++) {
		case 0:
			if (inSetup)
				return Step::finish(Outcome::Refused, Reason::Setup);
			if (!id && !client.isDemandOver(node_)) // somebody has set another one by now
				return Step::finish(Outcome::Sent);
			value_ = percent_ ? *percent_ : client.bridgeDemand(node_).value_or(0);
			return tellFan();
		case 1:
			if (!reply)
				return noReply();
			client.onDemandSent(node_, percent_, via_);
			seen_ = client.state().zone(node_).demand;
			return Step::wait(kRepeatAfter);
		case 2:
			if (!inSetup && client.state().zone(node_).demand == seen_) // else a remote or a sensor was faster
				return tellFan();
			break;
		default: break;
		}
		return Step::finish(Outcome::Sent);
	}

private:
	Step tellFan() const {
		const Register demand[] = {{reg::kDemand, value_}};
		return tell(reportRegisters(node_, demand));
	}

	uint8_t node_;
	std::optional<uint8_t> percent_, seen_;
	Via via_;
	uint16_t value_ = 0;
	int stage_ = 0;
};

class RestoreDemand : public Job {
public:
	explicit RestoreDemand(uint8_t node) : node_(node) {}
	Step next(Client &client, const Frame *reply) override {
		if (sent_ ? !reply : client.state().inSetup()) {
			client.restoreLater();
			return noReply();
		}
		const auto demand = client.ownDemand(node_) ? client.ownDemand(node_) : client.bridgeDemand(node_);
		if (sent_ || !demand.value_or(0))
			return Step::finish(Outcome::Sent);
		sent_ = true;
		const Register registers[] = {{reg::kDemand, *demand}};
		return tell(reportRegisters(node_, registers));
	}

private:
	uint8_t node_;
	bool sent_ = false;
};

// ---- overrides ----

// The fan returns a negative temperature with 32 bits, whatever was written.
bool holds(const OverrideState &item, const OverrideInfo &info, uint32_t raw, const Settings &settings) {
	return item.on && decodeOverride(info, item.raw, settings) == decodeOverride(info, raw, settings);
}

// Reads item 0 and then, if the fan says that an override is on, all the others.
class ReadOverrides : public Job {
public:
	Step next(Client &client, const Frame *reply) override {
		if (!asked_) {
			asked_ = true;
			return ask(overrideQuery(kHoldItem));
		}
		if (at_ == 0) {
			if (!reply)
				return noReply();
			if (!client.state().overrides[kHoldItem].on) {
				bool cleared = false;
				for (const OverrideInfo &o : overrideList()) {
					OverrideState &item = client.edit().overrides[o.item];
					cleared |= !item.known || item.on;
					item = {true, false, item.raw};
				}
				if (cleared)
					client.changed(Part::Overrides);
				return Step::finish();
			}
		}
		if (at_ == overrideList().size())
			return Step::finish();
		return ask(overrideQuery(overrideList()[at_++].item));
	}

private:
	bool asked_ = false;
	size_t at_ = 0;
};

// The fan keeps one count for all overrides together. Each write that switches an item on adds 1, and each that
// switches one off subtracts 1, whatever the item's state is. If a release brings the count to 0, the countdown stops,
// and another override can stay on forever. After a start the count is -2 until everything is released once. So: start
// with a release of everything if nothing is on, never repeat a write without reading the item first, and see at the
// end whether the hold time counts down. If it doesn't, release everything.
class Countdown {
public:
	// The next step, or empty when the countdown runs or when nothing is on.
	std::optional<Step> next(const OverrideState &hold, bool replied) {
		switch (stage_) {
		case Stage::Start:
			stage_ = Stage::First;
			return ask(overrideQuery(kHoldItem));
		case Stage::First:
			if (!replied)
				return noReply();
			if (!hold.on)
				return std::nullopt;
			before_ = hold.raw;
			stage_ = Stage::Wait;
			return Step::wait(kWait);
		case Stage::Wait:
			stage_ = Stage::Second;
			return ask(overrideQuery(kHoldItem));
		case Stage::Second:
			if (!replied)
				return noReply();
			if (!hold.on || hold.raw < before_)
				return std::nullopt;
			stage_ = Stage::Release;
			return ask(overrideWrite(kHoldItem, 0, false));
		case Stage::Release: break;
		}
		return replied ? Step::finish(Outcome::NotConfirmed, Reason::Unchanged) : noReply();
	}

private:
	enum class Stage : uint8_t { Start, First, Wait, Second, Release };
	static constexpr Time kWait = 1500 * kMillisecond; // the hold time has a resolution of 1 s

	Stage stage_ = Stage::Start;
	uint32_t before_ = 0;
};

//
// A valve must not move while the fan drives its valves to their end stops after a start. The client only notices a start
// when the fan asks for its nodes again, seconds after its first answers. So whenever the fan is quiet for longer than
// normal, an override of a valve waits until the fan asks again or until it is clear that the fan has stopped.
class SetOverrides : public Job {
public:
	SetOverrides(std::vector<OverrideValue> values, uint32_t hold)
		: values_(std::move(values)), hold_(hold), valve_(std::ranges::any_of(values_, movesValve, &OverrideValue::item)) {}

	Step next(Client &client, const Frame *frame) override {
		const State &state = client.state();
		bool reply = frame;
		if (stage_ == Stage::Stopped)
			return Step::finish(Outcome::NotConfirmed, Reason::Calibrating);
		if (valve_ && client.mayCalibrate()) {
			if (!wrote_)
				return Step::finish(Outcome::Refused, Reason::Calibrating);
			stage_ = Stage::Stopped; // a message can have reached the fan after its start
			return ask(overrideWrite(kHoldItem, 0, false));
		}
		if (valve_ && client.isFanQuiet()) {
			replied_ = waiting_ ? replied_ : reply;
			waiting_ = true;
			return Step::wait(kWaitForFan);
		}
		if (std::exchange(waiting_, false))
			reply = replied_;
		if (stage_ == Stage::Start) {
			stage_ = Stage::ReadHold;
			return ask(overrideQuery(kHoldItem));
		}
		if (!reply && stage_ != Stage::Written && stage_ != Stage::Countdown)
			return noReply();
		switch (stage_) {
		case Stage::Start: break;
		case Stage::ReadHold:
			if (state.overrides[kHoldItem].on)
				return writeHold();
			stage_ = Stage::Clear;
			wrote_ = true;
			return ask(overrideWrite(kHoldItem, 0, false));
		case Stage::Clear: return writeHold();
		case Stage::Hold: return readItem();
		case Stage::Item: {
			const OverrideValue &wanted = values_[at_];
			const OverrideInfo &info = *findOverride(wanted.item);
			const auto raw = encodeOverride(info, wanted.value, state.settings);
			if (!raw)
				return Step::finish(Outcome::Refused, Reason::Invalid);
			if (!holds(state.overrides[wanted.item], info, *raw, state.settings)) {
				if (++writes_ > kMaxWrites)
					return Step::finish(Outcome::NotConfirmed, Reason::Unchanged);
				stage_ = Stage::Written;
				return ask(overrideWrite(wanted.item, *raw, true), 1);
			}
			writes_ = 0;
			if (++at_ < values_.size())
				return readItem();
			stage_ = Stage::Countdown;
			return *countdown_.next(state.overrides[kHoldItem], true);
		}
		case Stage::Written: return readItem(); // with or without a reply
		case Stage::Countdown:
			if (auto step = countdown_.next(state.overrides[kHoldItem], reply))
				return *step;
			return state.overrides[kHoldItem].on ? Step::finish() : Step::finish(Outcome::NotConfirmed, Reason::Unchanged);
		case Stage::Stopped: break;
		}
		return noReply();
	}

private:
	enum class Stage : uint8_t { Start, ReadHold, Clear, Hold, Item, Written, Countdown, Stopped };
	static constexpr int kMaxWrites = 5;
	static constexpr Time kWaitForFan = 200 * kMillisecond;

	Step writeHold() {
		stage_ = Stage::Hold;
		wrote_ = true;
		return ask(overrideWrite(kHoldItem, hold_, true));
	}

	Step readItem() {
		stage_ = Stage::Item;
		return ask(overrideQuery(values_[at_].item));
	}

	std::vector<OverrideValue> values_;
	uint32_t hold_;
	bool valve_;
	bool wrote_ = false;
	bool waiting_ = false, replied_ = false; // for a quiet fan, and the answer that came before
	Stage stage_ = Stage::Start;
	Countdown countdown_;
	size_t at_ = 0;
	int writes_ = 0;
};

class ReleaseOverrides : public Job {
public:
	Step next(Client &client, const Frame *reply) override {
		if (!asked_) {
			asked_ = true;
			return ask(overrideWrite(kHoldItem, 0, false));
		}
		if (!reply)
			return noReply();
		if (client.state().overrides[kHoldItem].on)
			return Step::finish(Outcome::NotConfirmed, Reason::Unchanged);
		client.enqueue(readOverrides());
		return Step::finish();
	}

private:
	bool asked_ = false;
};

class ReleaseOverride : public Job {
public:
	explicit ReleaseOverride(uint8_t item) : item_(item) {}
	Step next(Client &client, const Frame *reply) override {
		const State &state = client.state();
		switch (stage_) {
		case Stage::Start: return readItem();
		case Stage::Item:
			if (!reply)
				return noReply();
			if (state.overrides[item_].on) {
				if (++writes_ > kMaxWrites)
					return Step::finish(Outcome::NotConfirmed, Reason::Unchanged);
				stage_ = Stage::Written;
				return ask(overrideWrite(item_, state.overrides[item_].raw, false), 1);
			}
			stage_ = Stage::Countdown;
			return *countdown_.next(state.overrides[kHoldItem], true);
		case Stage::Written: return readItem();
		case Stage::Countdown:
			if (auto step = countdown_.next(state.overrides[kHoldItem], reply))
				return *step;
			return Step::finish();
		}
		return noReply();
	}

private:
	enum class Stage : uint8_t { Start, Item, Written, Countdown };
	static constexpr int kMaxWrites = 5;

	Step readItem() {
		stage_ = Stage::Item;
		return ask(overrideQuery(item_));
	}

	uint8_t item_;
	Stage stage_ = Stage::Start;
	Countdown countdown_;
	int writes_ = 0;
};

// ---- valves ----

// Only a patched fan firmware reports valve positions in items 21 to 24. The original one returns the values of old
// overrides. The status has the positions of two of the valves, and those show which firmware it is.
class ReadValves : public Job {
public:
	Step next(Client &client, const Frame *reply) override {
		if (at_ > 0 && !reply)
			return noReply();
		if (at_ < std::size(kItems))
			return ask(at_++ == 0 ? query(cls::kStatus) : overrideQuery(kItems[at_ - 1]));
		State &state = client.edit();
		const auto steps = [&](uint8_t item) { return static_cast<double>(state.overrides[item].raw); };
		const double bypass = (100 - state.status->bypassOpen) * kBypassTravel / 100;
		const bool live = std::abs(steps(kFrost) - state.status->frostValveSteps) <= kTolerance &&
						  std::abs(steps(kBypass) - bypass) <= kTolerance;
		state.liveValves = live;
		const auto open = [&](uint8_t item) {
			return live ? std::optional(static_cast<float>(std::clamp(100 - steps(item) * 100 / kZoneTravel, 0.0, 100.0))) : std::nullopt;
		};
		state.zone(node::kSleeping).valveOpen = open(kSleepingValve);
		state.zone(node::kLiving).valveOpen = open(kLivingValve);
		client.changed(Part::Zones);
		return Step::finish();
	}

private:
	static constexpr uint8_t kFrost = 21, kBypass = 22, kSleepingValve = 23, kLivingValve = 24;
	static constexpr uint8_t kItems[] = {0, kFrost, kBypass, kSleepingValve, kLivingValve}; // the first is the status
	static constexpr double kBypassTravel = 2750, kZoneTravel = 1020, kTolerance = 60;
	size_t at_ = 0;
};

// ---- remotes ----

class ReadRemotes : public Job {
public:
	Step next(Client &client, const Frame *reply) override {
		const Bytes r = registersIn(reply);
		if (stage_ == Stage::Start) {
			stage_ = Stage::Count;
			return askBridge(readRegisters(node::kBridge, reg::kNodeCount, 1 + kMaxNodes));
		}
		if (stage_ == Stage::Count) {
			if (r.empty())
				return noReply();
			for (size_t i = 1; i <= std::min<size_t>(u16(r, 0), kMaxNodes); i++)
				if (const uint16_t n = u16(r, 2 * i); n >= kFirstRemote && n <= kLastRemote)
					nodes_.push_back(static_cast<uint8_t>(n));
			std::erase_if(client.edit().remotes, [&](const Remote &x) { return std::ranges::find(nodes_, x.node) == nodes_.end(); });
			stage_ = Stage::Node;
			return askNode(client);
		}
		// A device doesn't have every register, so go on without an answer.
		if (!r.empty())
			store(entry(client), r);
		else if (reply && kParts[part_].first == reg::kSignal)
			store(entry(client), std::array<uint8_t, 2>{}); // the bridge has none, so it hasn't heard the device
		if (++part_ == std::size(kParts)) {
			part_ = 0;
			at_++;
		}
		return askNode(client);
	}

private:
	enum class Stage : uint8_t { Start, Count, Node };
	struct Range {
		uint16_t first, count;
	};
	static constexpr uint16_t kMaxNodes = 12;
	static constexpr Range kParts[] = {
		{reg::kIdentity, 16}, {reg::kDeviceType, 2}, {reg::kLastHeard, 1}, {reg::kSignal, 1}, {reg::kSensorCo2, 1}, {reg::kDemand, 1}, {reg::kButton, 1},
	};

	Step askNode(Client &client) {
		if (at_ == nodes_.size()) {
			client.changed(Part::Remotes);
			return Step::finish();
		}
		if (part_ == 0 && !entry(client).name.empty()) // these don't change
			part_ = 1;
		if (part_ == 1 && entry(client).type.value_or(0))
			part_ = 2;
		return askBridge(readRegisters(nodes_[at_], kParts[part_].first, kParts[part_].count), Window::Bridge, 5);
	}

	Remote &entry(Client &client) const { return client.edit().remote(nodes_[at_]); }

	void store(Remote &remote, Bytes r) const {
		const uint16_t value = u16(r, 0);
		const std::optional<uint16_t> some = value == kNone ? std::nullopt : std::optional(value);
		switch (kParts[part_].first) {
		case reg::kIdentity:
			remote.rfId = u32(r, 0);
			remote.version = u16(r, 2 * 4);
			remote.name.clear();
			for (const uint8_t c : r.subspan(2 * 11, 10))
				if (c > ' ' && c < 0x7F)
					remote.name.push_back(static_cast<char>(c));
			break;
		case reg::kDeviceType:
			if (r.size() == 4)
				remote.type = static_cast<uint32_t>(u16(r, 2)) << 16 | value;
			break;
		case reg::kLastHeard: remote.lastHeard = some; break;
		case reg::kSignal:
			remote.signal = value ? std::optional(static_cast<int16_t>(value)) : std::nullopt;
			if (!value)
				remote.lastHeard = std::nullopt;
			break;
		case reg::kSensorCo2: remote.co2 = some; break;
		case reg::kDemand: remote.demand = value <= 100 ? std::optional<uint8_t>(value) : std::nullopt; break;
		case reg::kButton: remote.lastCommand = static_cast<uint8_t>(value); break;
		default: break;
		}
	}

	std::vector<uint8_t> nodes_;
	Stage stage_ = Stage::Start;
	size_t at_ = 0, part_ = 0;
};

// ---- registers ----

struct RegisterRange {
	uint8_t node;
	uint16_t first, count;
};

// What a scan of the real unit found. A read fails when the node lacks one of its registers, so these leave out the gaps.
std::vector<RegisterRange> registersToRead(const State &state) {
	struct Range {
		uint16_t first, count;
	};
	static constexpr Range kBridge[] = {{40000, 16}, {40016, 4}, {40023, 1}, {41100, 7}, {41118, 1}, {42000, 1}, {42100, 6}, {43000, 4}, {43006, 1}, {43900, 16}};
	static constexpr Range kZone[] = {
		{40050, 2}, {40071, 1}, {41000, 14}, {41018, 1}, {42000, 3}, {42100, 16}, {42116, 9}, {43000, 2}, {44001, 1}, {45018, 6}, {45025, 1}, {51000, 16}, {51016, 3},
	};
	static constexpr Range kDevice[] = {{40000, 16}, {40021, 2}, {40050, 2}, {40071, 1}, {40100, 1}, {40109, 1}, {41000, 1}, {41020, 1}, {41300, 1}, {41500, 1}, {51000, 2}};
	std::vector<RegisterRange> out;
	for (const Range &r : kBridge)
		out.push_back({node::kBridge, r.first, r.count});
	for (const Remote &remote : state.remotes)
		for (const Range &r : kDevice)
			out.push_back({remote.node, r.first, r.count});
	for (const Range &r : kZone) // in the order in which the fan visits the zones, because each has one moment per round
		for (uint8_t n = node::kHouse; n <= node::kSleeping; n++)
			if (state.hasZone(n))
				out.push_back({n, r.first, r.count});
	return out;
}

class ReadRegisters : public Job {
public:
	explicit ReadRegisters(std::vector<RegisterRange> list, size_t at = 0, bool answered = false) : list_(std::move(list)), at_(at), answered_(answered) {}
	Step next(Client &client, const Frame *reply) override {
		const RegisterRange r = list_[at_];
		if (!asked_) {
			asked_ = true;
			return askBridge(readRegisters(r.node, r.first, r.count), node::isZone(r.node) ? Window::ZoneNode : Window::Bridge, kTries);
		}
		RegisterBlock block{r.node, r.first, r.count};
		const Bytes values = registersIn(reply);
		for (size_t i = 0; i + 1 < values.size(); i += 2)
			block.values.push_back(u16(values, i));
		if (const auto rtu = reply ? Rtu::parse(*reply) : std::nullopt; rtu && rtu->isExceptionTo(Function::Read) && !rtu->body.empty())
			block.exception = rtu->body[0];
		client.onRegistersRead(std::move(block));
		answered_ |= reply != nullptr;
		if (++at_ == list_.size())
			return answered_ ? Step::finish() : noReply();
		client.goOnWith(*this, std::make_unique<ReadRegisters>(std::move(list_), at_, answered_));
		return Step::finish();
	}

private:
	static constexpr uint8_t kTries = 3;

	std::vector<RegisterRange> list_;
	size_t at_;
	bool answered_;
	bool asked_ = false;
};

// ---- settings, filter and faults ----

class ReadSettings : public Job {
public:
	explicit ReadSettings(size_t at = 0, bool missed = false) : at_(at), missed_(missed) {}
	Step next(Client &client, const Frame *reply) override {
		if (!asked_) {
			asked_ = true;
			return ask(settingQuery(settingList()[at_].index), kPollTries);
		}
		missed_ |= !reply;
		if (++at_ == settingList().size())
			return missed_ ? noReply() : Step::finish();
		client.goOnWith(*this, std::make_unique<ReadSettings>(at_, missed_));
		return Step::finish();
	}

private:
	size_t at_;
	bool missed_;
	bool asked_ = false;
};

class WriteSetting : public Job {
public:
	WriteSetting(uint8_t index, double value) : index_(index), value_(value) {}
	Step next(Client &client, const Frame *reply) override {
		const Setting &setting = client.state().settings[index_];
		switch (stage_) {
		case Stage::Start: return read();
		case Stage::Read: {
			if (!reply)
				return noReply();
			const auto raw = setting.datatype.encode(value_);
			if (!raw || !setting.accepts(value_) || check(settingWrite(index_, *raw), client.state().settings) != Refusal::None)
				return Step::finish(Outcome::Refused, Reason::Invalid);
			if (setting.datatype.encode(setting.value) == raw) {
				if (writes_ && findSetting(index_)->group == SettingGroup::FanSpeeds)
					client.onSpeedsChanged();
				return Step::finish();
			}
			if (++writes_ > kMaxWrites)
				return Step::finish(Outcome::NotConfirmed, Reason::Unchanged);
			stage_ = Stage::Written;
			return ask(settingWrite(index_, *raw), 1);
		}
		case Stage::Written: return read(); // the fan doesn't always reply to a write
		}
		return noReply();
	}

private:
	enum class Stage : uint8_t { Start, Read, Written };
	static constexpr int kMaxWrites = 4;

	Step read() {
		stage_ = Stage::Read;
		return ask(settingQuery(index_));
	}

	uint8_t index_;
	double value_;
	Stage stage_ = Stage::Start;
	int writes_ = 0;
};

// Each message that arrives counts as a cleaning, so read the counters before sending another one.
class ResetFilter : public Job {
public:
	explicit ResetFilter(FilterAction action) : action_(action) {}
	Step next(Client &client, const Frame *reply) override {
		switch (stage_) {
		case Stage::Start: return read();
		case Stage::Read: {
			if (!reply || !client.state().counters)
				return noReply();
			const Counters now = *client.state().counters;
			if (!writes_)
				before_ = now;
			else if (now.filterDays != before_.filterDays || now.filterCleanings != before_.filterCleanings)
				return Step::finish();
			const bool visible = action_ == FilterAction::Cleaned || before_.filterDays || before_.filterCleanings;
			if (writes_ == (visible ? kMaxWrites : 1))
				return visible ? Step::finish(Outcome::NotConfirmed, Reason::Unchanged) : Step::finish(Outcome::Sent);
			writes_++;
			stage_ = Stage::Written;
			return ask(filterReset(action_), 1);
		}
		case Stage::Written: // the answer to an earlier query may still come, with the old counters
			stage_ = Stage::Waited;
			return Step::wait(kLate);
		case Stage::Waited: return read();
		}
		return noReply();
	}

private:
	enum class Stage : uint8_t { Start, Read, Written, Waited };
	static constexpr int kMaxWrites = 4;
	static constexpr Time kLate = 1 * kSecond;

	Step read() {
		stage_ = Stage::Read;
		return ask(query(cls::kCounters));
	}

	FilterAction action_;
	Counters before_;
	Stage stage_ = Stage::Start;
	int writes_ = 0;
};

class ClearFaultCounts : public Job {
public:
	Step next(Client &client, const Frame *reply) override {
		static constexpr uint8_t kAll[] = {6, 1, 1, 1, 1, 1, 1};
		switch (stage_++) {
		case 0: return ask(*Frame::build(kFan, cls::kFaultCounts, Type::Change, kAll));
		case 1: return reply ? ask(query(cls::kFaultCounts)) : noReply();
		default: break;
		}
		if (!reply || !client.state().faultCounts)
			return noReply();
		const bool clear = std::ranges::all_of(*client.state().faultCounts, [](uint8_t n) { return n == 0; });
		return clear ? Step::finish() : Step::finish(Outcome::NotConfirmed, Reason::Unchanged);
	}

private:
	int stage_ = 0;
};

class ClearFaultHistory : public Job {
public:
	Step next(Client &client, const Frame *reply) override {
		static constexpr uint8_t kFirst[] = {0, 5};
		switch (stage_++) {
		case 0: return ask(*Frame::build(kFan, cls::kFaultHistory, Type::Change, {}));
		case 1: return reply ? ask(query(cls::kFaultHistory, kFirst)) : noReply();
		default: break;
		}
		if (!reply || !client.state().faultHistory)
			return noReply();
		return client.state().faultHistory->empty() ? Step::finish() : Step::finish(Outcome::NotConfirmed, Reason::Unchanged);
	}

private:
	int stage_ = 0;
};

constexpr size_t kLongData = 19;

void put(std::array<uint8_t, kLongData> &data, size_t at, uint32_t value) {
	for (int shift = 24; shift >= 0; shift -= 8)
		data[at++] = static_cast<uint8_t>(value >> shift);
}

} // namespace

Frame query(uint16_t messageClass, Bytes data) { return *Frame::build(kFan, messageClass, Type::Query, data); }

Frame settingQuery(uint8_t index) {
	std::array<uint8_t, kLongData> data{};
	data[17] = index;
	return query(cls::kSetting, data);
}

Frame settingWrite(uint8_t index, uint32_t raw) {
	std::array<uint8_t, kLongData> data{};
	put(data, 0, raw);
	data[17] = index;
	return *Frame::build(kFan, cls::kSetting, Type::Change, data);
}

Frame overrideQuery(uint8_t item) {
	const uint8_t data[] = {item};
	return query(cls::kOverride, data);
}

Frame overrideWrite(uint8_t item, uint32_t raw, bool on) {
	std::array<uint8_t, kLongData> data{};
	data[0] = item;
	put(data, 1, on ? raw : 0);
	data[18] = on;
	return *Frame::build(kFan, cls::kOverride, Type::Change, data);
}

Frame filterReset(FilterAction action) {
	// Menu 4 with item 0 or 1: value 1, minimum 0, maximum 1, step 1, datatype 0x0C, and the item's name.
	std::array<uint8_t, 29> data{4, 0, 0, 0, 0, 1, 0, 0, 0, 0, 0, 0, 0, 1, 0, 0, 0, 1, 0x0C};
	const bool replaced = action == FilterAction::Replaced;
	data[1] = replaced;
	const char *name = replaced ? "NEW       " : "CLEAN     ";
	std::copy_n(name, 10, data.begin() + 19);
	return *Frame::build(kFan, cls::kMenu, Type::Change, data);
}

std::unique_ptr<Job> read(Frame query) { return std::make_unique<Read>(query); }
std::unique_ptr<Job> inject(Frame frame) { return std::make_unique<Inject>(frame); }
std::unique_ptr<Job> readZone(uint8_t node) { return std::make_unique<ReadZone>(node); }
std::unique_ptr<Job> readOverrides() { return std::make_unique<ReadOverrides>(); }
std::unique_ptr<Job> readValves() { return std::make_unique<ReadValves>(); }
std::unique_ptr<Job> readSettings() { return std::make_unique<ReadSettings>(); }
std::unique_ptr<Job> readAllRegisters(const State &state) { return std::make_unique<ReadRegisters>(registersToRead(state)); }
std::unique_ptr<Job> readRemotes() { return std::make_unique<ReadRemotes>(); }
std::unique_ptr<Job> setMode(uint8_t node, ModeCode mode, uint8_t minutes, Via via) { return std::make_unique<SetMode>(node, mode, minutes, via); }
std::unique_ptr<Job> forwardMode(uint8_t node, uint16_t word) { return std::make_unique<ForwardMode>(node, word); }
std::unique_ptr<Job> repeatBridgeMode(uint8_t node, uint16_t word, uint16_t before) { return std::make_unique<RepeatBridgeMode>(node, word, before); }
std::unique_ptr<Job> setDemand(uint8_t node, std::optional<uint8_t> percent, Via via) { return std::make_unique<SetDemand>(node, percent, via); }
std::unique_ptr<Job> restoreDemand(uint8_t node) { return std::make_unique<RestoreDemand>(node); }
std::unique_ptr<Job> setOverrides(std::vector<OverrideValue> values, uint32_t hold) { return std::make_unique<SetOverrides>(std::move(values), hold); }
std::unique_ptr<Job> releaseOverride(uint8_t item) { return std::make_unique<ReleaseOverride>(item); }
std::unique_ptr<Job> releaseOverrides() { return std::make_unique<ReleaseOverrides>(); }
std::unique_ptr<Job> writeSetting(uint8_t index, double value) { return std::make_unique<WriteSetting>(index, value); }
std::unique_ptr<Job> resetFilter(FilterAction action) { return std::make_unique<ResetFilter>(action); }
std::unique_ptr<Job> clearFaultCounts() { return std::make_unique<ClearFaultCounts>(); }
std::unique_ptr<Job> clearFaultHistory() { return std::make_unique<ClearFaultHistory>(); }

} // namespace hru::jobs
