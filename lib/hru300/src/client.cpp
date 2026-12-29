// SPDX-License-Identifier: GPL-3.0-or-later
#include "client.h"

#include <algorithm>
#include <utility>

#include "jobs.h"

namespace hru {

namespace {

constexpr size_t kMaxCommands = 16;
constexpr Time kWindowLimit = 5 * kSecond; // the fan visits all its nodes in about 1.8 s
constexpr Time kEchoLimit = 200 * kMillisecond;
constexpr Time kRestartOnce = 30 * kSecond;  // several signs of one restart come within this time
constexpr Time kRestoreDelay = 35 * kSecond; // the fan sets up its nodes, and puts them in auto after 23 s
constexpr Time kRestoreAgain = 10 * kSecond; // after a message that didn't go out
constexpr Time kEndAgain = 30 * kSecond;     // the same for the end of a demand
constexpr Time kTimerMessages = 5 * kSecond; // both messages of a remote about a timer come within this time
constexpr Time kZonesFollow = 20 * kSecond;  // a change to one zone reaches the other one within this time
constexpr uint8_t kMaxTimer = 30;
constexpr Time kPollAgain = 15 * kSecond;     // after a poll without a reply
constexpr uint8_t kMenuSettings = 5;         // 0 to 2 are the speeds, and 5 is the desired temperature
constexpr Time kSettingsCheck = 30 * kSecond; // looks for settings that are still missing
// After a start the fan drives its valves to their end stops, one after another, in about 45 s. An override during that
// time cancels the move, and then the fan has the wrong position until its next start.
constexpr Time kValveCalibration = 90 * kSecond;
constexpr Time kZonesAppear = 5 * kSecond; // a round of the fan through all nodes takes 1.8 s

} // namespace

const char *key(Outcome outcome) {
	switch (outcome) {
	case Outcome::Done: return "done";
	case Outcome::Sent: return "sent";
	case Outcome::Refused: return "refused";
	case Outcome::NotConfirmed: return "not_confirmed";
	}
	return "";
}

const char *text(Reason reason) {
	switch (reason) {
	case Reason::None: return "";
	case Reason::NotReady: return "the unit is not ready";
	case Reason::NotAllowed: return "overrides and settings are switched off";
	case Reason::Unsupported: return "this unit is not supported";
	case Reason::OtherVersion: return "this setting can have another number in this version of the fan's firmware";
	case Reason::NoZone: return "this unit has no Duo Zone, only the house";
	case Reason::Setup: return "the unit is in zone set-up";
	case Reason::Pairing: return "the unit is pairing or clearing remotes and sensors";
	case Reason::Calibrating: return "the valves may still be moving to their end stops after a start, try again in 90 s";
	case Reason::Invalid: return "unknown item, or value out of range";
	case Reason::Busy: return "too many commands are waiting";
	case Reason::NoReply: return "no reply";
	case Reason::Unchanged: return "the old value is still there";
	case Reason::Running: return "the add-on is already reading them";
	}
	return "";
}

Step Step::send(Exchange e) {
	Step s;
	s.kind = Kind::Send;
	s.exchange = std::move(e);
	return s;
}

Step Step::wait(Time time) {
	Step s;
	s.kind = Kind::Pause;
	s.pause = time;
	return s;
}

Step Step::finish(Outcome outcome, Reason reason) {
	Step s;
	s.outcome = outcome;
	s.reason = reason;
	return s;
}

Client::Client(Host &host, Periods periods) : host_(host), periods_(periods) {}

// ---- commands ----

uint32_t Client::refuse(Reason reason) {
	results_.push_back({++lastId_, Outcome::Refused, reason});
	return lastId_;
}

uint32_t Client::command(std::unique_ptr<Job> job, Blocked blocked) {
	if (!state_.device)
		return refuse(Reason::NotReady);
	if (!state_.device->isSupported())
		return refuse(Reason::Unsupported);
	if (blocked != Blocked::Never && state_.pairing)
		return refuse(Reason::Pairing);
	if (blocked == Blocked::Setup && state_.inSetup())
		return refuse(Reason::Setup);
	if (commands_.size() >= kMaxCommands)
		return refuse(Reason::Busy);
	job->id = ++lastId_;
	job->whilePairing = blocked == Blocked::Never;
	commands_.push_back(std::move(job));
	return lastId_;
}

uint32_t Client::zoneCommand(uint8_t node, std::unique_ptr<Job> job) {
	if (!state_.hasZone(node))
		return refuse(state_.house ? Reason::NoZone : Reason::NotReady);
	return command(std::move(job), Blocked::Setup);
}

uint32_t Client::setMode(uint8_t node, ModeCode mode, Via via) {
	if (!node::isZone(node) || mode == ModeCode::Timer || !isSafeMode(static_cast<uint8_t>(mode)) ||
		(node == node::kHouse && mode == ModeCode::AutoNight))
		return refuse(Reason::Invalid);
	return zoneCommand(node, jobs::setMode(node, mode, 0, via));
}

uint32_t Client::setTimer(uint8_t node, uint8_t minutes, Via via) {
	if (!node::isZone(node) || (minutes != 10 && minutes != 20 && minutes != 30))
		return refuse(Reason::Invalid);
	return zoneCommand(node, jobs::setMode(node, ModeCode::Timer, minutes, via));
}

uint32_t Client::setDemand(uint8_t node, std::optional<uint8_t> percent, Via via) {
	if (!node::isZone(node) || percent.value_or(0) > 100)
		return refuse(Reason::Invalid);
	return zoneCommand(node, jobs::setDemand(node, percent, via));
}

uint32_t Client::setOverrides(std::vector<OverrideValue> values, uint32_t holdSeconds) {
	if (!allowed_)
		return refuse(Reason::NotAllowed);
	bool valid = !values.empty() && holdSeconds >= kMinHold && holdSeconds <= kMaxHold;
	for (const OverrideValue &v : values) {
		const OverrideInfo *info = findOverride(v.item);
		valid = valid && info && encodeOverride(*info, v.value, state_.settings);
	}
	if (!valid)
		return refuse(Reason::Invalid);
	if (mayCalibrate() && std::ranges::any_of(values, movesValve, &OverrideValue::item))
		return refuse(Reason::Calibrating);
	return command(jobs::setOverrides(std::move(values), holdSeconds), Blocked::Never);
}

uint32_t Client::releaseOverride(uint8_t item) {
	if (!allowed_)
		return refuse(Reason::NotAllowed);
	return findOverride(item) ? command(jobs::releaseOverride(item), Blocked::Never) : refuse(Reason::Invalid);
}

uint32_t Client::releaseOverrides() { return allowed_ ? command(jobs::releaseOverrides(), Blocked::Never) : refuse(Reason::NotAllowed); }

uint32_t Client::writeSetting(uint8_t index, double value) {
	if (!allowed_)
		return refuse(Reason::NotAllowed);
	const SettingInfo *info = findSetting(index);
	if (state_.device && state_.device->isSupported() && !knowsSetting(index))
		return refuse(Reason::OtherVersion);
	return info && info->writable ? command(jobs::writeSetting(index, value)) : refuse(Reason::Invalid);
}

bool Client::knowsSetting(uint8_t index) const {
	return state_.device && (state_.device->isTested() || (state_.device->isSupported() && index < kFirstVersionedSetting));
}

bool Client::isRunning(uint32_t id) const {
	return id && ((job_ && job_->id == id) || std::ranges::any_of(low_, [id](const auto &job) { return job->id == id; }));
}

uint32_t Client::readSettings() {
	if (!state_.device)
		return refuse(Reason::NotReady);
	if (!state_.device->isSupported())
		return refuse(Reason::Unsupported);
	if (state_.pairing)
		return refuse(Reason::Pairing);
	if (isRunning(settingsId_))
		return refuse(Reason::Running);
	std::erase_if(low_, [](const auto &job) { return !job->id; }); // the client's own reads of settings
	settingsReadAt_ = now_;
	speedsChanged_ = false;
	enqueueLow(jobs::readSettings());
	return settingsId_ = low_.back()->id = ++lastId_;
}

// Only reads, so any unit is fine.
uint32_t Client::readRegisters() {
	if (state_.pairing)
		return refuse(Reason::Pairing);
	if (!bus_.isPolling(now_))
		return refuse(Reason::NotReady);
	if (isRunning(registersId_))
		return refuse(Reason::Running);
	registers_.clear();
	enqueueLow(jobs::readAllRegisters(state_));
	return registersId_ = low_.back()->id = ++lastId_;
}

uint32_t Client::resetFilter(FilterAction action) { return command(jobs::resetFilter(action)); }
uint32_t Client::clearFaultCounts() { return command(jobs::clearFaultCounts()); }
uint32_t Client::clearFaultHistory() { return command(jobs::clearFaultHistory()); }

Refusal Client::inject(const Frame &frame, uint32_t &id) {
	id = 0;
	if (frame.is(cls::kOverride, Type::Change))
		return Refusal::Override;
	if (const Refusal r = check(frame, state_.settings); r != Refusal::None)
		return r;
	const auto rtu = Rtu::parse(frame);
	const bool changes = rtu ? !rtu->is(Function::Read) : frame.type() != static_cast<uint8_t>(Type::Query);
	if (changes && !(state_.device && state_.device->isSupported()))
		id = refuse(state_.device ? Reason::Unsupported : Reason::NotReady);
	else if (frame.is(cls::kSetting, Type::Change) && !allowed_)
		id = refuse(Reason::NotAllowed);
	else if (state_.pairing && !isAllowedWhilePairing(frame))
		id = refuse(Reason::Pairing);
	else if (injected_.size() >= kMaxCommands)
		id = refuse(Reason::Busy);
	else {
		injected_.push_back(jobs::inject(frame));
		id = injected_.back()->id = ++lastId_;
		injected_.back()->whilePairing = isAllowedWhilePairing(frame);
	}
	return Refusal::None;
}

void Client::enqueue(std::unique_ptr<Job> job) { commands_.push_back(std::move(job)); }
void Client::enqueueLow(std::unique_ptr<Job> job) { low_.push_back(std::move(job)); }

void Client::goOnWith(Job &job, std::unique_ptr<Job> rest) {
	rest->id = std::exchange(job.id, 0);
	enqueueLow(std::move(rest));
}

// ---- the bus ----

bool Client::transmit(const Frame &frame) {
	if (check(frame, state_.settings) != Refusal::None || (bus_.isPairing(now_) && !isAllowedWhilePairing(frame)))
		return false;
	dropOldEchoes(now_); // also when the sniffer reads nothing
	echoes_.push_back({frame, now_ + kEchoLimit});
	if (host_.send(frame))
		return true;
	echoes_.pop_back();
	return false;
}

void Client::dropOldEchoes(Time at) {
	while (!echoes_.empty() && echoes_.front().until < at)
		echoes_.pop_front();
}

bool Client::isEcho(const Frame &frame, Time at) {
	dropOldEchoes(at);
	const auto it = std::ranges::find(echoes_, frame, &Echo::frame);
	if (it == echoes_.end())
		return false;
	echoes_.erase(it);
	return true;
}

void Client::onFrame(const Frame &frame, Time at) {
	if (isEcho(frame, at))
		return;
	bus_.onFrame(frame, at);
	decode(frame);
	if (phase_ == Phase::Reply && isReply(frame))
		advance(&frame);
}

bool Client::isReply(const Frame &frame) const {
	const Frame &sent = exchange_.frame;
	if (sent.dest() == kFan) {
		if (frame.source() != kFan || frame.dest() != kDisplay || !frame.is(sent.messageClass(), Type::Report))
			return false;
		const Bytes q = sent.data(), a = frame.data();
		switch (sent.messageClass()) {
		case cls::kSetting: return a.size() == q.size() && a[17] == q[17];
		case cls::kOverride: return a.size() == 19 && a[0] == q[0];
		case cls::kMenu: return a.size() == 29 && a[0] == q[0] && a[1] == q[1];
		default: return true;
		}
	}
	// The display sends the bridge's answer to the fan, whoever asked.
	const auto q = Rtu::parse(sent);
	const auto a = Rtu::parse(frame);
	if (!q || !a || frame.source() != kDisplay || a->node != q->node)
		return false;
	if ((a->function & 0x7F) != q->function)
		return false;
	if (a->function & 0x80)
		return bus_.isAway(q->node);
	if (q->is(Function::Read))
		return bus_.isAway(q->node) && !a->body.empty() && a->body.size() == 1u + a->body[0] && a->body[0] == 2 * u16(q->body, 2);
	return a->body.size() == 4 && std::ranges::equal(a->body, q->body.first(4));
}

void Client::decode(const Frame &frame) {
	if (const auto rtu = Rtu::parse(frame))
		return decodeTunnel(frame, *rtu);
	// The menus of the display change a few settings.
	if (frame.is(cls::kMenu, Type::Change) && !frame.data().empty() && (frame.data()[0] == 1 || frame.data()[0] == 2))
		onSpeedsChanged();
	if (frame.source() != kFan || frame.type() != static_cast<uint8_t>(Type::Report))
		return;
	const Bytes d = frame.data();
	// Stores a decoded value and reports the part that changed.
	const auto store = [this](auto &to, auto &&value, Part part) {
		if (value) {
			to = std::move(value);
			changed(part);
		}
	};
	switch (frame.messageClass()) {
	case cls::kDeviceType: store(state_.device, decodeDeviceType(d), Part::Device); break;
	case cls::kStatusFormat: state_.statusFormatKnown = isKnownStatusFormat(d); break;
	case cls::kStatus:
		if (state_.statusFormatKnown) {
			const uint8_t fault = state_.status ? state_.status->fault : 0;
			store(state_.status, decodeStatus(d), Part::Status);
			if (state_.status && state_.status->fault != fault)
				due_[static_cast<size_t>(Poll::FaultCounts)] = due_[static_cast<size_t>(Poll::FaultHistory)] = now_;
		}
		break;
	case cls::kCounters: store(state_.counters, decodeCounters(d), Part::Counters); break;
	case cls::kFaultCounts: store(state_.faultCounts, decodeFaultCounts(d), Part::Faults); break;
	case cls::kFaultHistory: store(state_.faultHistory, decodeFaultHistory(d), Part::Faults); break;
	case cls::kDisplayContent: store(state_.display, decodeDisplay(d), Part::Display); break;
	case cls::kSetting:
		if (const auto s = decodeSetting(d); s && knowsSetting(s->first)) {
			state_.settings[s->first] = s->second;
			changed(Part::Settings);
		}
		break;
	case cls::kOverride:
		if (d.size() == 19 && d[0] < state_.overrides.size()) {
			state_.overrides[d[0]] = {true, d[18] != 0, u32(d, 1)};
			if (d[0] == kHoldItem) {
				state_.holdTime = u32(d, 1);
				state_.holdReadAt = now_;
				if (d[18] && *state_.holdTime) { // read it again as soon as the overrides have ended
					Time &due = due_[static_cast<size_t>(Poll::Hold)];
					due = std::min(due, now_ + (*state_.holdTime + 1) * kSecond);
				}
			}
			changed(Part::Overrides);
		}
		break;
	default: break;
	}
}

void Client::decodeTunnel(const Frame &frame, const Rtu &rtu) {
	if (frame.source() == kFan) {
		seenLiving_ |= rtu.node == node::kLiving;
		seenSleeping_ |= rtu.node == node::kSleeping;
		if (rtu.node == node::kHouse && !houseSeenAt_)
			houseSeenAt_ = now_;
		if (!state_.duoZone && seenLiving_ && seenSleeping_) {
			state_.house = state_.duoZone = true;
			changed(Part::Device);
		}
		// The fan does this only while it starts.
		if (rtu.node == node::kBridge && rtu.is(Function::Read) && rtu.body.size() == 4 && u16(rtu.body, 0) == reg::kIdentity)
			onFanRestart();
		if (!rtu.is(Function::Write) || !node::isZone(rtu.node) || rtu.body.size() < 5)
			return;
		const uint16_t first = u16(rtu.body, 0), count = u16(rtu.body, 2);
		if (rtu.body.size() != 5u + 2u * count)
			return;
		const auto value = [&](uint16_t number) -> std::optional<uint16_t> {
			if (number < first || number >= first + count)
				return std::nullopt;
			return u16(rtu.body, 5 + 2 * (number - first));
		};
		// For the house this register is always 0.
		if (const auto setup = value(reg::kZoneSetup); setup && rtu.node != node::kHouse && state_.zoneSetup != (*setup == 0)) {
			state_.zoneSetup = *setup == 0;
			changed(Part::Device);
		}
		if (const auto word = value(reg::kMode)) {
			own(rtu.node).fanWord = word;
			adoptMode(rtu.node, *word);
		}
		return;
	}
	if (!rtu.is(Function::Report) || rtu.body.empty() || rtu.body.size() != 1u + 4u * rtu.body[0])
		return;
	for (size_t at = 1; at < rtu.body.size(); at += 4) {
		const uint16_t number = u16(rtu.body, at), value = u16(rtu.body, at + 2);
		if (node::isZone(rtu.node)) {
			Zone &zone = state_.zone(rtu.node);
			switch (number) {
			case reg::kMode: // the bridge only reports what a remote sent
				adoptMode(rtu.node, value, true);
				if (zone.mode() == ModeCode::Timer)
					onRemoteTimer(rtu.node);
				break;
			case reg::kDemand: // the last one counts, so this ends a demand from the add-on
				// After a start, each sensor reports 0 when the bridge first hears it. That isn't a new wish.
				if (value == 0 && own(rtu.node).demand && !own(rtu.node).bridgeDemand.value_or(0)) {
					own(rtu.node).bridgeDemand = 0;
					restoreDemand(rtu.node);
					break;
				}
				own(rtu.node).demand.reset();
				own(rtu.node).bridgeDemand = value <= 100 ? std::optional<uint8_t>(value) : std::nullopt;
				zone.demand = own(rtu.node).bridgeDemand;
				zone.source = Source::Remote;
				zone.via = Via::None;
				break;
			case reg::kZoneCo2: zone.co2 = value == kNone ? std::nullopt : std::optional(value); break;
			case reg::kTimer:
				if (rtu.node == node::kHouse)
					onHouseTimer(static_cast<uint8_t>(std::min<uint16_t>(value, kMaxTimer)));
				else
					zone.timer = static_cast<uint8_t>(std::min<uint16_t>(value, 0xFF));
				break;
			default: continue;
			}
			changed(Part::Zones);
			continue;
		}
		if (rtu.node <= node::kSleeping)
			continue;
		Remote &remote = state_.remote(rtu.node);
		switch (number) {
		case reg::kDemand: remote.demand = value <= 100 ? std::optional<uint8_t>(value) : std::nullopt; break;
		case reg::kButton: remote.lastCommand = static_cast<uint8_t>(value); break;
		case reg::kButton + 1: onRemoteMinutes(static_cast<uint8_t>(std::min<uint16_t>(value, kMaxTimer))); break;
		case reg::kSensorCo2: remote.co2 = value == kNone ? std::nullopt : std::optional(value); break;
		default: break;
		}
		remote.lastHeard = 0;
		changed(Part::Remotes);
	}
}

// ---- zones ----

// The fan or the bridge has a mode word that may be new.
void Client::adoptMode(uint8_t node, uint16_t word, bool fromRemote) {
	Zone &zone = state_.zone(node);
	Own &mine = own(node);
	if (zone.modeWord == word)
		return;
	const bool first = !zone.modeWord;
	zone.modeWord = word;
	mine.wanted.reset();
	mine.forwards = 0;
	// Auto-night, and auto for the house, change the other zones too.
	uint8_t leader = 0;
	for (uint8_t other = node::kHouse; other <= node::kSleeping; other++)
		if (other != node && own(other).modeAt && now_ - own(other).modeAt < kZonesFollow && (!leader || own(other).modeAt > own(leader).modeAt))
			leader = other;
	const auto mode = zone.mode();
	const bool follows = leader && !fromRemote && (mode == ModeCode::Auto || mode == ModeCode::AutoNight);
	if (!first) {
		zone.source = follows ? Source::AddOn : Source::Remote;
		zone.via = follows ? own(leader).modeVia : Via::None;
	}
	zone.confirmed = true;
	if (mode != ModeCode::Timer) {
		zone.timer = 0;
		mine.timerEnd = 0;
	}
	changed(Part::Zones);
}

void Client::onZoneRead(uint8_t node, Bytes registers) {
	Zone &zone = state_.zone(node);
	Own &mine = own(node);
	const auto at = [&](uint16_t number) { return u16(registers, 2 * (number - reg::kDemand)); };

	const uint16_t raw = at(reg::kDemand);
	const std::optional<uint8_t> demand = raw <= 100 ? std::optional<uint8_t>(raw) : std::nullopt;
	if (demand.value_or(0) != mine.bridgeDemand.value_or(0) && zone.modeWord) // a remote or a sensor changed it, and the add-on missed the message
		mine.demand.reset();
	mine.bridgeDemand = demand;
	if (!mine.demand)
		zone.demand = demand;

	const uint16_t co2 = at(reg::kZoneCo2);
	if (node != node::kHouse)
		zone.co2 = co2 == kNone ? std::nullopt : std::optional(co2);

	const uint16_t word = at(reg::kMode);
	const bool changedHere = zone.modeWord && *zone.modeWord != word;
	if (mine.wanted && word == mine.before) {
		enqueue(jobs::repeatBridgeMode(node, *mine.wanted, mine.before));
	} else {
		if (mine.wanted == word) {
			mine.wanted.reset();
			zone.confirmed = true;
		}
		adoptMode(node, word);
		if (changedHere && zone.mode() == ModeCode::Timer) // the add-on missed the message about the zone
			onRemoteTimer(node);
		if (node != node::kHouse) {
			zone.timer = static_cast<uint8_t>(std::min<uint16_t>(at(reg::kTimer), 0xFF));
			if (changedHere)
				mine.forwards = 2; // the add-on missed the remote's message, so maybe the fan did too
		}
		// The fan ignores a word that it already has. A mode of the house also changes the zones, so an old one stays away.
		const bool repair = node != node::kHouse && (changedHere || now_ - mine.repairedAt >= periods_.repair || !mine.repairedAt);
		// The fan knows a word that came from itself, and may have moved on since. Its first ones have the number 0.
		const bool fromFan = mine.fanWord == word || word >> 8 == 0;
		if (!fromFan && (repair || mine.forwards)) {
			mine.repairedAt = now_;
			mine.forwards -= mine.forwards > 0;
			forwardMode(node, word);
		}
	}
	changed(Part::Zones);
}

void Client::forwardMode(uint8_t node, uint16_t word) {
	const uint8_t code = static_cast<uint8_t>(word);
	const bool startsHouseTimer = node == node::kHouse && code == static_cast<uint8_t>(ModeCode::Timer);
	if (!state_.device || !state_.device->isSupported() || state_.inSetup() || !isSafeMode(code) || startsHouseTimer)
		return;
	enqueue(jobs::forwardMode(node, word));
}

void Client::onModeSent(uint8_t node, uint16_t word, uint16_t before, bool confirmed, Via via) {
	Zone &zone = state_.zone(node);
	Own &mine = own(node);
	const auto old = zone.mode();
	zone.modeWord = word;
	mine.modeVia = via;
	if (zone.mode() != old || zone.mode() == ModeCode::Timer) { // a new timer is a change, the same mode again isn't
		zone.source = Source::AddOn;
		zone.via = via;
	}
	zone.confirmed = confirmed;
	mine.wanted = confirmed ? std::nullopt : std::optional(word);
	mine.before = before;
	mine.modeAt = now_;
	if (node == node::kHouse)
		for (Own &any : own_)
			any.forwards = 0; // the house's mode replaces those of the zones
	mine.forwards = node == node::kHouse ? 1 : 2;
	if (zone.mode() != ModeCode::Timer) {
		zone.timer = 0;
		mine.timerEnd = 0;
	}
	changed(Part::Zones);
}

void Client::onDemandSent(uint8_t node, std::optional<uint8_t> percent, Via via) {
	Zone &zone = state_.zone(node);
	Own &mine = own(node);
	const auto demand = percent ? percent : mine.bridgeDemand;
	// Home Assistant can send the same demand again and again, to keep it from ending. That isn't a change.
	if ((percent || mine.demand) && demand != zone.demand) {
		zone.source = Source::AddOn;
		zone.via = via;
	}
	mine.demand = percent;
	mine.demandAt = now_;
	mine.endedAt = 0;
	zone.demand = demand;
	changed(Part::Zones);
}

// The fan counts down the timer of the house itself and doesn't report it, so the client counts along.
void Client::onHouseTimer(uint8_t minutes) {
	if (minutes == 0)
		return;
	own(node::kHouse).timerEnd = now_ + minutes * kMinute;
	state_.zone(node::kHouse).timer = minutes;
}

// The minutes come from the remote, and its message doesn't say for which zone they are. The other message does.
void Client::onRemoteTimer(uint8_t node) {
	timerNode_ = node;
	timerNodeAt_ = now_;
	if (timerMinutes_ && now_ - timerMinutesAt_ <= kTimerMessages && node == node::kHouse)
		onHouseTimer(timerMinutes_);
	timerMinutes_ = 0;
}

void Client::onRemoteMinutes(uint8_t minutes) {
	if (!timerNode_ || now_ - timerNodeAt_ > kTimerMessages) {
		timerMinutes_ = minutes;
		timerMinutesAt_ = now_;
	} else if (timerNode_ == node::kHouse && state_.zone(node::kHouse).mode() == ModeCode::Timer) {
		onHouseTimer(minutes);
	}
}

bool Client::isDemandOver(uint8_t node) const {
	return demandLimit_ && own(node).demand && now_ - own(node).demandAt >= demandLimit_;
}

void Client::watchTimers() {
	Own &house = own(node::kHouse);
	if (house.timerEnd) {
		const uint8_t left = house.timerEnd > now_ ? static_cast<uint8_t>((house.timerEnd - now_ + kMinute - 1) / kMinute) : 0;
		if (left != state_.zone(node::kHouse).timer) {
			state_.zone(node::kHouse).timer = left;
			changed(Part::Zones);
		}
		if (!left)
			house.timerEnd = 0;
	}
	if (state_.pairing || state_.inSetup() || paused_) // nothing takes these jobs from the queue during a pause
		return;
	// The demand stays until the fan has got the message, so this comes back if that fails.
	for (uint8_t node = node::kHouse; node <= node::kSleeping; node++)
		if (Own &mine = own(node); isDemandOver(node) && (!mine.endedAt || now_ - mine.endedAt >= kEndAgain)) {
			mine.endedAt = now_;
			enqueue(jobs::setDemand(node, std::nullopt, Via::None));
		}
}

// ---- pairing ----

void Client::watchPairing() {
	const bool pairing = bus_.isPairing(now_);
	if (pairing == state_.pairing)
		return;
	state_.pairing = pairing;
	changed(Part::Device);
	changed(Part::Status);
	if (!pairing) {
		demandsLost_ = true;
		for (Own &mine : own_)
			mine.repairedAt = 0; // the next reading of a zone gives the fan its mode again
		for (Remote &remote : state_.remotes) { // another device can have this node now, so read these again
			remote.rfId = 0;
			remote.type.reset();
			remote.version = 0;
			remote.name.clear();
		}
		changed(Part::Remotes);
		for (const Poll poll : {Poll::Status, Poll::House, Poll::Living, Poll::Sleeping, Poll::Remotes})
			due_[static_cast<size_t>(poll)] = now_;
		return;
	}
	// The user's commands end now, because pairing can take hours. The client's own jobs wait.
	const auto drop = [this](std::unique_ptr<Job> &job, Outcome outcome) {
		if (!job || job->whilePairing)
			return false;
		if (job->id)
			results_.push_back({job->id, outcome, Reason::Pairing});
		return job->id != 0;
	};
	for (auto *queue : {&injected_, &commands_, &low_})
		std::erase_if(*queue, [&](std::unique_ptr<Job> &job) { return drop(job, Outcome::Refused); });
	if (job_ && !job_->whilePairing) {
		drop(job_, Outcome::NotConfirmed);
		if (polling_)
			due_[static_cast<size_t>(*polling_)] = now_;
		polling_.reset();
		job_.reset();
		phase_ = Phase::Idle;
	}
}

// The first job of a queue, or while pairing the first one that may run.
std::unique_ptr<Job> Client::takeJob(std::deque<std::unique_ptr<Job>> &queue) {
	const auto it = std::ranges::find_if(queue, [this](const auto &job) { return !state_.pairing || job->whilePairing; });
	if (it == queue.end())
		return nullptr;
	auto job = std::move(*it);
	queue.erase(it);
	return job;
}

// ---- restarts ----

void Client::onFanRestart() {
	if (restartedAt_ && now_ - restartedAt_ < kRestartOnce)
		return;
	restartedAt_ = now_;
	restoreAt_ = now_ + kRestoreDelay;
	valvesReadyAt_ = now_ + kValveCalibration;
	state_.overrides.fill({});
	state_.holdTime.reset();
	due_.fill(now_ + 2 * kSecond);
	for (Own &mine : own_)
		mine.repairedAt = 0;
	changed(Part::Overrides);
}

// The fan forgets modes and demands when it restarts. The next zone reads bring back the modes of both zones.
void Client::restoreAfterRestart() {
	restoreAt_ = 0;
	const Zone &house = state_.zone(node::kHouse);
	if (house.modeWord && (house.mode() == ModeCode::Low || house.mode() == ModeCode::High))
		forwardMode(node::kHouse, *house.modeWord);
	for (uint8_t node = node::kHouse; node <= node::kSleeping; node++)
		if (own(node).demand.value_or(0) || own(node).bridgeDemand.value_or(0))
			restoreDemand(node);
}

// Gives the fan a demand that it has lost.
void Client::restoreDemand(uint8_t node) {
	if (state_.device && state_.device->isSupported())
		enqueue(jobs::restoreDemand(node));
}

void Client::restoreLater() {
	if (!restoreAt_)
		restoreAt_ = now_ + kRestoreAgain;
}

void Client::forwardLater(uint8_t node) { own(node).forwards = std::max<uint8_t>(own(node).forwards, 1); }

// Some of them are the range of others, so read all of them again.
void Client::onSpeedsChanged() {
	speedsChanged_ = true;
	due_[static_cast<size_t>(Poll::Settings)] = now_ + kSecond;
}

// ---- running jobs ----

void Client::tick(Time now) {
	now_ = now;
	if (!started_) {
		started_ = true;
		valvesReadyAt_ = now + kValveCalibration; // the fan may have started together with the add-on
		due_.fill(now);
	}
	while (!results_.empty()) {
		const Result result = results_.front();
		results_.pop_front();
		host_.onResult(result);
	}

	const bool polling = bus_.isPolling(now);
	if (wasPolling_ && !polling)
		fanWasSilent_ = true;
	if (polling && fanWasSilent_) {
		fanWasSilent_ = false;
		onFanRestart();
	}
	wasPolling_ = polling;
	if (!state_.house && houseSeenAt_ && polling && now - *houseSeenAt_ >= kZonesAppear) {
		state_.house = true;
		changed(Part::Device);
	}
	if (polling || now >= waitUntil_)
		waitUntil_ = 0;
	if (state_.bridgeSilent != bus_.isBridgeSilent(now)) {
		state_.bridgeSilent = !state_.bridgeSilent;
		changed(Part::Device);
	}
	watchPairing();
	if (restoreAt_ && now >= restoreAt_ && !state_.inSetup())
		restoreAfterRestart();
	if (demandsLost_ && !state_.inSetup()) {
		demandsLost_ = false;
		// A sensor that has just joined reports 0 to the fan. After a start of the fan, restoreAfterRestart() does this.
		for (uint8_t node = node::kHouse; node <= node::kSleeping && !restoreAt_; node++)
			if (own(node).demand.value_or(0))
				restoreDemand(node);
	}
	watchTimers();

	switch (phase_) {
	case Phase::Idle:
		if (waitUntil_ || (paused_ && injected_.empty()))
			return;
		job_ = takeJob(injected_);
		if (!job_ && !paused_)
			job_ = takeJob(commands_);
		if (!job_ && !paused_) {
			pickPoll();
			if (!job_)
				job_ = takeJob(low_);
		}
		if (job_)
			advance(nullptr);
		break;
	case Phase::Window:
		if (bus_.isOpen(exchange_.window, exchange_.window == Window::ZoneNode ? Rtu::parse(exchange_.frame)->node : 0, try_, now))
			attempt();
		else if (exchange_.window != Window::Fan && (!polling || state_.bridgeSilent))
			advance(nullptr); // the moment won't come
		else if (now >= phaseEnd_)
			failedTry();
		break;
	case Phase::Reply:
		if (now >= phaseEnd_)
			failedTry();
		break;
	case Phase::Pause:
		if (now >= phaseEnd_) {
			if (exchange_.frame.bytes().empty())
				advance(nullptr);
			else {
				phase_ = Phase::Window;
				phaseEnd_ = now + kWindowLimit;
			}
		}
		break;
	}
}

void Client::attempt() {
	if (!transmit(exchange_.frame))
		return failedTry();
	if (!exchange_.expectsReply) {
		const Frame sent = exchange_.frame;
		return advance(&sent);
	}
	phase_ = Phase::Reply;
	phaseEnd_ = now_ + exchange_.timeout;
}

void Client::failedTry() {
	if (++try_ >= exchange_.tries)
		return advance(nullptr);
	phase_ = Phase::Pause;
	phaseEnd_ = now_ + exchange_.pause;
}

// Asks the job for its next step.
void Client::advance(const Frame *reply) {
	Step step = job_->next(*this, reply);
	try_ = 0;
	switch (step.kind) {
	case Step::Kind::Send:
		exchange_ = std::move(step.exchange);
		phase_ = Phase::Window;
		phaseEnd_ = now_ + kWindowLimit;
		break;
	case Step::Kind::Pause:
		exchange_ = {};
		phase_ = Phase::Pause;
		phaseEnd_ = now_ + step.pause;
		break;
	case Step::Kind::Finish:
		if (job_->id)
			results_.push_back({job_->id, step.outcome, step.reason});
		if (polling_ && step.outcome == Outcome::NotConfirmed) {
			Time &due = due_[static_cast<size_t>(*polling_)];
			due = std::min(due, now_ + kPollAgain);
		}
		polling_.reset();
		job_.reset();
		phase_ = Phase::Idle;
		break;
	}
}

Time Client::period(Poll poll) const {
	switch (poll) {
	case Poll::Device:
	case Poll::StatusFormat: return periods_.device;
	case Poll::Status: return periods_.status;
	case Poll::Display: return periods_.display;
	case Poll::Hold: return periods_.overrides;
	case Poll::Counters: return periods_.counters;
	case Poll::FaultCounts:
	case Poll::FaultHistory: return periods_.faults;
	case Poll::House:
	case Poll::Living:
	case Poll::Sleeping: return periods_.zones;
	case Poll::Valves: return periods_.valves;
	default: return periods_.remotes;
	}
}

std::unique_ptr<Job> Client::makePoll(Poll poll) {
	static constexpr uint8_t kLastFaults[] = {0, 5}; // the first entry, and how many
	const bool polling = bus_.isPolling(now_) && !state_.bridgeSilent, zones = polling && state_.duoZone, house = polling && state_.house;
	switch (poll) {
	case Poll::Device: return jobs::read(jobs::query(cls::kDeviceType));
	case Poll::StatusFormat: return jobs::read(jobs::query(cls::kStatusFormat));
	case Poll::Status: return jobs::read(jobs::query(cls::kStatus));
	case Poll::Display: return jobs::read(jobs::query(cls::kDisplayContent));
	case Poll::Hold: return jobs::readOverrides();
	case Poll::Counters: return jobs::read(jobs::query(cls::kCounters));
	case Poll::FaultCounts: return jobs::read(jobs::query(cls::kFaultCounts));
	case Poll::FaultHistory: return jobs::read(jobs::query(cls::kFaultHistory, kLastFaults));
	case Poll::House: return house ? jobs::readZone(node::kHouse) : nullptr;
	case Poll::Living: return zones ? jobs::readZone(node::kLiving) : nullptr;
	case Poll::Sleeping: return zones ? jobs::readZone(node::kSleeping) : nullptr;
	case Poll::Valves: return state_.status && state_.device && state_.device->isTested() ? jobs::readValves() : nullptr;
	case Poll::Remotes: return house ? jobs::readRemotes() : nullptr;
	case Poll::Settings:
		if (state_.device && state_.device->isSupported() && low_.empty()) {
			const bool all = !settingsReadAt_ || now_ - *settingsReadAt_ >= periods_.settings;
			if (all)
				settingsReadAt_ = now_;
			for (const SettingInfo &s : settingList())
				if (knowsSetting(s.index) && (all || !state_.settings[s.index].known || (speedsChanged_ && s.index <= kMenuSettings)))
					enqueueLow(jobs::read(jobs::settingQuery(s.index)));
			speedsChanged_ = false;
		}
		return nullptr;
	default: return nullptr;
	}
}

void Client::pickPoll() {
	auto first = std::ranges::min_element(due_);
	if (state_.pairing) // the others wait
		first = std::ranges::min(due_.begin() + static_cast<int>(Poll::Status), due_.begin() + static_cast<int>(Poll::Hold), {}, [](auto at) { return *at; });
	if (*first > now_)
		return;
	const Poll poll = static_cast<Poll>(first - due_.begin());
	job_ = makePoll(poll);
	if (job_) {
		polling_ = poll;
		job_->whilePairing = poll == Poll::Status || poll == Poll::Hold;
	}
	if (poll == Poll::Settings)
		*first = now_ + (settingsReadAt_ ? kSettingsCheck : kSecond);
	else
		*first = now_ + (job_ ? period(poll) : kSecond);
}

} // namespace hru
