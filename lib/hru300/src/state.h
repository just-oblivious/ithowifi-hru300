// SPDX-License-Identifier: GPL-3.0-or-later
// Everything that the library knows about the unit, and the decoding of the fan's replies.
#pragma once

#include <string>
#include <vector>

#include "modbus.h"
#include "overrides.h"

namespace hru {

using Time = uint64_t; // microseconds, from any starting point

inline constexpr Time kMillisecond = 1000;
inline constexpr Time kSecond = 1000 * kMillisecond;
inline constexpr Time kMinute = 60 * kSecond;

enum class OperatingMode : uint8_t {
	Standby,
	Error,
	Pairing,
	Setup,
	HeatRecovery,
	HeatRecoveryBalanced,
	FrostProtection,
	FrostProtectionReduced,
	ColdRecovery,
	SummerBypass,
};

const char *key(OperatingMode mode);

struct DeviceType {
	uint8_t group = 0, id = 0, hardware = 0, firmware = 0;

	bool isHru300() const { return group == 7 && id == 1; }
	bool isSupported() const { return isHru300(); }
	// The library was built for and tested with this version of the fan's firmware, v3.11.2.
	bool isTested() const { return isHru300() && firmware == kTestedFirmware; }

	static constexpr uint8_t kTestedFirmware = 10;
};

struct Status {
	uint8_t fault = 0;
	OperatingMode mode = OperatingMode::Standby;
	// A temperature is empty when its sensor is broken.
	std::optional<float> outsideTemperature;
	std::optional<float> intakeTemperature; // T_blend
	float supplyFlow = 0;
	std::optional<float> supplyTemperature;
	std::optional<float> extractTemperature;
	std::optional<float> exhaustTemperature;
	float extractFlow = 0;
	float fanSpeedRelative = 0;
	float fanSpeedAbsolute = 0;
	uint8_t controlHysteresis = 0;
	uint8_t coolingTimer = 0;
	uint8_t heatingTimer = 0;
	float supplyMassFlow = 0;
	float extractMassFlow = 0;
	float bypassOpen = 0;
	uint8_t supplySetpoint = 0;
	float frostHysteresis = 0;
	uint16_t frostValveSteps = 0;
	uint16_t frostHours = 0;
	uint16_t frostSpeedReduction = 0;
	uint16_t frostSampleTimer = 0;
	uint16_t fanSpeed = 0;
	std::optional<float> extractProbeHeated;
	std::optional<float> supplyProbeHeated;
	uint16_t flowSetpoint = 0;
	bool adjusting = false;
	uint16_t fanCurrentRaw = 0; // the service tool calls it a current in mA, but the values are too high for that
	uint16_t fanCurrentSetpointRaw = 0;
	std::optional<float> humidity;
	std::optional<uint16_t> co2;
};

struct Counters {
	uint32_t runTime = 0; // hours
	uint16_t filterDays = 0;
	uint16_t filterCleanings = 0;
	uint16_t lifespan = 0; // hours
};

using FaultCounts = std::array<uint8_t, 6>; // B01 to B05 and E01

struct FaultRecord {
	uint8_t code = 0;
	uint32_t seconds = 0; // run time of the unit at that moment
};

struct DisplayContent {
	enum class Icon : uint8_t { Off, On, Blinking };
	static constexpr size_t kIcons = 14;
	static const char *iconKey(size_t icon);

	std::array<Icon, kIcons> icons{};
	uint8_t ledColour = 0;
	uint8_t ledPattern = 0;
	double value = 0;
	std::array<char, 6> text{};
};

struct OverrideState {
	bool known = false;
	bool on = false;
	uint32_t raw = 0;
};

enum class ModeCode : uint8_t { Low = 0x01, Medium = 0x02, High = 0x03, Timer = 0x0D, Auto = 0x18, AutoNight = 0x19 };

const char *key(ModeCode mode); // null for a code that the add-on never sends

enum class Source : uint8_t { Unknown, AddOn, Remote };
enum class Via : uint8_t { None, Mqtt, Web }; // how a command came to the add-on. None: the add-on itself

struct Zone {
	std::optional<uint16_t> modeWord; // the mode code, with a sequence number in the high byte
	std::optional<uint8_t> demand;    // the demand that the fan has
	std::optional<uint16_t> co2;
	uint8_t timer = 0; // minutes left
	Source source = Source::Unknown; // of the last change
	Via via = Via::None;             // only for a change by the add-on
	bool confirmed = false; // the bridge has the last mode that the add-on sent
	std::optional<float> valveOpen;

	std::optional<ModeCode> mode() const;
};

struct Remote {
	uint8_t node = 0;
	uint32_t rfId = 0; // registers 0x9C40 and 0x9C41
	std::optional<uint32_t> type; // 0 for a device that has none, no value until the bridge answers
	uint16_t version = 0;
	std::string name;
	std::optional<uint16_t> lastHeard; // seconds, only after the bridge has heard it
	std::optional<int16_t> signal;     // dBm
	std::optional<uint16_t> co2;
	std::optional<uint8_t> demand;
	std::optional<uint8_t> lastCommand;
};

struct State {
	std::optional<DeviceType> device;
	bool statusFormatKnown = false; // the status has the layout that decodeStatus() expects
	std::optional<Status> status;
	std::optional<Counters> counters;
	std::optional<FaultCounts> faultCounts;
	std::optional<std::vector<FaultRecord>> faultHistory;
	std::optional<DisplayContent> display;
	Settings settings;
	std::array<OverrideState, 33> overrides; // by item
	std::optional<uint32_t> holdTime;        // seconds left, or the hold time when no countdown runs
	Time holdReadAt = 0;                     // when the fan said so
	std::array<Zone, 3> zones;               // house, living, sleeping
	bool bridgeSilent = false; // the RF Bridge no longer answers the fan, so the zones and remotes can be old
	bool pairing = false;   // the fan pairs or clears remotes and sensors
	bool zoneSetup = false; // the fan sets up the zones
	bool house = false;     // the fan polls the node of the house. Without Duo Zone, it is the only one.
	bool duoZone = false;   // the fan polls the nodes of both zones
	std::optional<bool> liveValves; // the patched fan firmware that reports the valve positions
	std::vector<Remote> remotes; // sorted by node

	Zone &zone(uint8_t node) { return zones[node - node::kHouse]; }
	const Zone &zone(uint8_t node) const { return zones[node - node::kHouse]; }
	// Adds the remote if it isn't in the list yet.
	Remote &remote(uint8_t node);
	// The seconds until all overrides end. Empty when none is on.
	std::optional<uint32_t> holdLeft(Time now) const;
	bool hasZone(uint8_t node) const { return node == node::kHouse ? house : node::isZone(node) && duoZone; }
	bool inSetup() const { return pairing || zoneSetup || (status && status->mode == OperatingMode::Setup); }
};

// Consecutive registers of the RF bridge or a node behind it, as a reading for debugging found them.
struct RegisterBlock {
	uint8_t node = 0;
	uint16_t first = 0, count = 0;
	std::vector<uint16_t> values = {}; // empty when the node refused or didn't answer
	uint8_t exception = 0;             // why it refused, 0 for no answer
};

// Each returns empty when the data doesn't have the expected length.
std::optional<DeviceType> decodeDeviceType(Bytes data);
bool isKnownStatusFormat(Bytes data);
std::optional<Status> decodeStatus(Bytes data);
std::optional<Counters> decodeCounters(Bytes data);
std::optional<FaultCounts> decodeFaultCounts(Bytes data);
std::optional<std::vector<FaultRecord>> decodeFaultHistory(Bytes data);
std::optional<DisplayContent> decodeDisplay(Bytes data);
// The setting in a reply, with its index.
std::optional<std::pair<uint8_t, Setting>> decodeSetting(Bytes data);

// The text on the display for a fault code, for example W01. Null for a code that is not known.
const char *faultText(uint8_t code);

} // namespace hru
