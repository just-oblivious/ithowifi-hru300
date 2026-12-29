// SPDX-License-Identifier: GPL-3.0-or-later
// Reads the unit and carries out commands. It does no I/O of its own: the firmware or a test hands it every frame on the
// bus and the time, and sends the frames that it asks for.
#pragma once

#include <deque>
#include <memory>

#include "bus.h"
#include "guard.h"

namespace hru {

enum class Outcome : uint8_t {
	Done,         // confirmed by the fan or the bridge
	Sent,         // sent, but the fan has no way to confirm it
	Refused,      // nothing was sent
	NotConfirmed, // sent, or tried, without a confirmation
};

enum class Reason : uint8_t {
	None,
	NotReady,      // the unit hasn't been identified
	NotAllowed,    // overrides and settings are switched off
	Unsupported,   // another unit
	OtherVersion,  // a setting that can have another index in this fan firmware
	NoZone,        // a unit without Duo Zone
	Setup,         // the unit is in zone set-up
	Pairing,       // the unit pairs or clears remotes and sensors
	Calibrating,   // the fan may still be driving its valves to their end stops
	Invalid,       // unknown item, or a value out of range
	Busy,          // too many commands are waiting
	NoReply,
	Unchanged,     // the fan or the bridge still has the old value
	Running,       // an earlier command is still doing the same
};

const char *key(Outcome outcome);
const char *text(Reason reason);

struct Result {
	uint32_t id = 0;
	Outcome outcome = Outcome::Done;
	Reason reason = Reason::None;
};

enum class Part : uint8_t { Device, Status, Counters, Faults, Display, Settings, Overrides, Zones, Remotes };

// What the client needs from its surroundings.
class Host {
public:
	virtual ~Host() = default;
	// Puts a frame on the bus. False when that failed.
	virtual bool send(const Frame &frame) = 0;
	virtual void onResult(const Result &result) = 0;
	virtual void onChange(Part part) = 0;
};

enum class FilterAction : uint8_t { Cleaned, Replaced };

struct OverrideValue {
	uint8_t item;
	double value;
};

class Client;

// A message with its answer, retries included.
struct Exchange {
	Frame frame;
	Window window = Window::Fan;
	uint8_t tries = 10;
	Time timeout = 500 * kMillisecond;
	Time pause = 300 * kMillisecond; // between tries
	bool expectsReply = true;
};

struct Step {
	enum class Kind : uint8_t { Send, Pause, Finish };
	Kind kind = Kind::Finish;
	Exchange exchange;
	Time pause = 0;
	Outcome outcome = Outcome::Done;
	Reason reason = Reason::None;

	static Step send(Exchange e);
	static Step wait(Time time);
	static Step finish(Outcome outcome = Outcome::Done, Reason reason = Reason::None);
};

// A job is a series of steps. next() gets the answer to the message of the step before, or null when none came.
class Job {
public:
	virtual ~Job() = default;
	virtual Step next(Client &client, const Frame *reply) = 0;
	uint32_t id = 0; // 0 for the client's own jobs, which report no result
	bool whilePairing = false; // sends only what isAllowedWhilePairing()
};

struct Periods {
	Time status = 10 * kSecond;
	Time display = 5 * kSecond;
	Time overrides = 30 * kSecond;
	Time zones = 30 * kSecond;
	Time valves = 30 * kSecond;
	Time counters = 15 * kMinute;
	Time faults = 15 * kMinute;
	Time remotes = 5 * kMinute;
	Time settings = 60 * kMinute; // someone can change them on the display or with a remote
	Time device = 60 * kMinute;
	Time repair = 5 * kMinute; // sends the bridge's mode to the fan again, in case the fan missed it
};

class Client {
public:
	explicit Client(Host &host, Periods periods = {});

	// Every frame on the bus, those from the add-on itself included.
	void onFrame(const Frame &frame, Time at);
	// At least every 2 ms, because the moments to send are short.
	void tick(Time now);

	const State &state() const { return state_; }

	// Overrides and settings are off until the user has allowed them. The rest only needs a unit that the client knows.
	void allowOverridesAndSettings(bool allowed) { allowed_ = allowed; }
	// Stops the client's own messages, for debugging. Commands wait, except inject().
	void pause(bool paused) { paused_ = paused; }
	// After a power cut, the fan and the display first have to find each other. Sends nothing until the fan asks the display
	// for its nodes, or until this time.
	void waitForFan(Time until) { waitUntil_ = until; }
	// Ends a demand from the add-on that hasn't been sent again for this long. 0 switches it off.
	void setDemandLimit(Time limit) { demandLimit_ = limit; }

	// Commands. Each returns an id, and Host::onResult() reports the result later.
	uint32_t setMode(uint8_t node, ModeCode mode, Via via = Via::None);
	uint32_t setTimer(uint8_t node, uint8_t minutes, Via via = Via::None);                 // 10, 20 or 30
	uint32_t setDemand(uint8_t node, std::optional<uint8_t> percent, Via via = Via::None); // empty: end the add-on's demand
	uint32_t setOverrides(std::vector<OverrideValue> values, uint32_t holdSeconds = kDefaultHold);
	uint32_t releaseOverride(uint8_t item);
	uint32_t releaseOverrides();
	uint32_t writeSetting(uint8_t index, double value);
	// These only read, one message at a time, so that other commands and the polls can go in between.
	uint32_t readSettings();
	uint32_t readRegisters(); // of the RF bridge and all nodes behind it, for debugging
	const std::vector<RegisterBlock> &registers() const { return registers_; } // from the last readRegisters()
	uint32_t resetFilter(FilterAction action);
	uint32_t clearFaultCounts();
	uint32_t clearFaultHistory();

	// Sends a frame as it is, for debugging, also while the client is paused. It passes the same check and waits for the same
	// moments as every other frame. The id is for the result, and stays 0 when the check refuses the frame.
	Refusal inject(const Frame &frame, uint32_t &id);

	// The rest is for the jobs.
	State &edit() { return state_; }
	void changed(Part part) { host_.onChange(part); }
	Time now() const { return now_; }
	void enqueue(std::unique_ptr<Job> job);    // before the next poll
	void enqueueLow(std::unique_ptr<Job> job); // when nothing else has to be done
	void onZoneRead(uint8_t node, Bytes registers);
	void goOnWith(Job &job, std::unique_ptr<Job> rest); // later, when nothing else has to be done. The rest reports the result.
	void onRegistersRead(RegisterBlock block) { registers_.push_back(std::move(block)); }
	void onModeSent(uint8_t node, uint16_t word, uint16_t before, bool confirmed, Via via);
	void onDemandSent(uint8_t node, std::optional<uint8_t> percent, Via via);
	bool isDemandOver(uint8_t node) const;        // the add-on's demand has reached its limit
	void restoreLater();                          // the fan didn't get a mode or a demand back
	void forwardLater(uint8_t node);              // the fan didn't get a mode
	void onHouseTimer(uint8_t minutes);
	// Whether the fan may be driving its valves to their end stops now, or is about to, because it has started or has stopped.
	bool mayCalibrate() const { return now_ < valvesReadyAt_ || fanWasSilent_ || !bus_.isPolling(now_); }
	// The fan may have started again a moment ago, but that isn't certain yet.
	bool isFanQuiet() const { return bus_.isQuiet(now_); }
	void onSpeedsChanged(); // or the desired temperature, the other setting in the menus of the display
	std::optional<uint8_t> ownDemand(uint8_t node) const { return own(node).demand; } // set by the add-on and still valid
	std::optional<uint8_t> bridgeDemand(uint8_t node) const { return own(node).bridgeDemand; }

private:
	enum class Phase : uint8_t { Idle, Window, Reply, Pause };
	enum class Poll : uint8_t {
		Device, StatusFormat, Status, Display, Hold, Counters, FaultCounts, FaultHistory,
		House, Living, Sleeping, Valves, Remotes, Settings, Count
	};

	// What the client remembers about a zone besides its state.
	struct Own {
		std::optional<uint8_t> demand;       // set by the add-on
		Time demandAt = 0;
		Time endedAt = 0;                    // when the client last tried to end it
		std::optional<uint8_t> bridgeDemand; // from a remote or a sensor
		std::optional<uint16_t> wanted;      // a mode word that the bridge hasn't confirmed
		uint16_t before = 0;                 // what the bridge had then
		std::optional<uint16_t> fanWord;     // the last mode word that the fan gave the bridge
		Time modeAt = 0;                     // the add-on's last mode
		Via modeVia = Via::None;             // and how it came to the add-on
		Time repairedAt = 0;
		uint8_t forwards = 0; // how many more times to send the mode to the fan, which doesn't confirm it
		Time timerEnd = 0; // the house only
	};

	Own &own(uint8_t node) { return own_[node - node::kHouse]; }
	const Own &own(uint8_t node) const { return own_[node - node::kHouse]; }

	// When a command has to wait for the user: never, while the unit pairs devices, or also during zone set-up.
	enum class Blocked : uint8_t { Never, Pairing, Setup };

	uint32_t command(std::unique_ptr<Job> job, Blocked blocked = Blocked::Pairing);
	uint32_t refuse(Reason reason);
	bool isRunning(uint32_t id) const; // a job with parts
	bool knowsSetting(uint8_t index) const;
	uint32_t zoneCommand(uint8_t node, std::unique_ptr<Job> job);
	void advance(const Frame *reply);
	void attempt();
	void failedTry();
	bool isReply(const Frame &frame) const;
	void dropOldEchoes(Time at);
	bool isEcho(const Frame &frame, Time at);
	bool transmit(const Frame &frame);
	void decode(const Frame &frame);
	void decodeTunnel(const Frame &frame, const Rtu &rtu);
	void adoptMode(uint8_t node, uint16_t word, bool fromRemote = false);
	void forwardMode(uint8_t node, uint16_t word);
	void restoreDemand(uint8_t node);
	void onFanRestart();
	void onRemoteTimer(uint8_t node);
	void onRemoteMinutes(uint8_t minutes);
	void watchTimers();
	void watchPairing();
	std::unique_ptr<Job> takeJob(std::deque<std::unique_ptr<Job>> &queue);
	void restoreAfterRestart();
	void pickPoll();
	std::unique_ptr<Job> makePoll(Poll poll);
	Time period(Poll poll) const;

	Host &host_;
	Periods periods_;
	State state_;
	BusTracker bus_;
	std::array<Own, 3> own_{};

	Time now_ = 0;
	bool started_ = false;
	bool allowed_ = false;
	bool paused_ = false;
	Time waitUntil_ = 0;
	Time demandLimit_ = 0;
	bool wasPolling_ = false;
	bool fanWasSilent_ = false;
	Time restartedAt_ = 0;
	Time valvesReadyAt_ = 0;
	bool demandsLost_ = false; // pairing may have cost the fan the add-on's demands
	Time restoreAt_ = 0; // when to give the fan its modes and demands back, 0 for never
	bool seenLiving_ = false, seenSleeping_ = false;
	// A remote starts a timer with two messages, one about the zone and one with the minutes, about a second apart.
	uint8_t timerNode_ = 0, timerMinutes_ = 0;
	Time timerNodeAt_ = 0, timerMinutesAt_ = 0;
	std::optional<Time> houseSeenAt_; // the first time that the fan polled the node of the house

	std::deque<std::unique_ptr<Job>> injected_;
	std::deque<std::unique_ptr<Job>> commands_;
	std::deque<std::unique_ptr<Job>> low_;
	std::deque<Result> results_; // reported from tick(), after the caller has got its id
	std::unique_ptr<Job> job_;
	Exchange exchange_;
	Phase phase_ = Phase::Idle;
	unsigned try_ = 0;
	Time phaseEnd_ = 0;

	std::array<Time, static_cast<size_t>(Poll::Count)> due_{};
	std::optional<Poll> polling_; // what job_ reads, if it is a poll
	std::optional<Time> settingsReadAt_;
	uint32_t settingsId_ = 0, registersId_ = 0; // the last commands to read them
	std::vector<RegisterBlock> registers_;
	bool speedsChanged_ = false;

	struct Echo {
		Frame frame;
		Time until;
	};
	std::deque<Echo> echoes_;
	uint32_t lastId_ = 0;
};

} // namespace hru
