// SPDX-License-Identifier: GPL-3.0-or-later
#include "state.h"

#include <algorithm>

namespace hru {

namespace {

// Reads the fields of a message in order.
class Reader {
public:
	explicit Reader(Bytes data) : data_(data) {}
	uint8_t byte() { return data_[at_++]; }
	uint16_t word() {
		at_ += 2;
		return u16(data_, at_ - 2);
	}
	std::optional<float> temperature() {
		const auto raw = static_cast<int16_t>(word());
		return raw == kOpenCircuit ? std::nullopt : std::optional(raw / 100.0f);
	}

private:
	static constexpr int16_t kOpenCircuit = -0x8000; // what the fan reports for a sensor without a connection

	Bytes data_;
	size_t at_ = 0;
};

constexpr uint8_t kStatusFormat[] = {
	0x00, 0x00, 0x92, 0x92, 0x11, 0x92, 0x92, 0x92, 0x11, 0x0F, 0x0F, 0x00, 0x00, 0x00, 0x12, 0x12,
	0x0F, 0x00, 0x01, 0x10, 0x10, 0x10, 0x10, 0x10, 0x92, 0x92, 0x10, 0x00, 0x10, 0x10, 0x0F, 0x10,
};
constexpr size_t kStatusSize = 52;
constexpr uint8_t kNoHumidity = 0xFF;

struct IconBits {
	const char *key;
	uint8_t bit; // the bit for on. The next one is for blinking.
};
constexpr IconBits kIconBits[DisplayContent::kIcons] = {
	{"drop", 0}, {"filter", 2}, {"moon", 8}, {"sun", 10}, {"flame", 12}, {"frost", 14}, {"gear", 20},
	{"hand", 22}, {"clock", 24}, {"thermometer", 26}, {"fan", 28}, {"bar_1", 30}, {"bar_2", 16}, {"bar_3", 18},
};

} // namespace

const char *DisplayContent::iconKey(size_t icon) { return kIconBits[icon].key; }

const char *key(OperatingMode mode) {
	static constexpr const char *keys[] = {
		"standby", "error", "pairing", "setup", "heat_recovery", "heat_recovery_balanced",
		"frost_protection", "frost_protection_reduced", "cold_recovery", "summer_bypass",
	};
	const auto i = static_cast<size_t>(mode);
	return i < std::size(keys) ? keys[i] : "unknown";
}

const char *key(ModeCode mode) {
	switch (mode) {
	case ModeCode::Low: return "low";
	case ModeCode::Medium: return "medium";
	case ModeCode::High: return "high";
	case ModeCode::Timer: return "timer";
	case ModeCode::Auto: return "auto";
	case ModeCode::AutoNight: return "auto_night";
	}
	return nullptr;
}

const char *faultText(uint8_t code) {
	static constexpr const char *warnings[] = {"W01", "W02", "W03"};
	static constexpr const char *faults[] = {"B01", "B02", "B03", "B04", "B05", "B06", "B07", "B08", "B09"};
	if (code >= 1 && code <= 3)
		return warnings[code - 1];
	if (code >= 51 && code <= 59)
		return faults[code - 51];
	return code == 101 ? "E01" : nullptr;
}

Remote &State::remote(uint8_t node) {
	auto it = std::ranges::lower_bound(remotes, node, {}, &Remote::node);
	if (it == remotes.end() || it->node != node) {
		it = remotes.emplace(it);
		it->node = node;
	}
	return *it;
}

std::optional<uint32_t> State::holdLeft(Time now) const {
	if (!holdTime || !overrides[kHoldItem].on)
		return std::nullopt;
	const Time passed = now > holdReadAt ? (now - holdReadAt) / kSecond : 0;
	return passed < *holdTime ? *holdTime - static_cast<uint32_t>(passed) : 0;
}

std::optional<ModeCode> Zone::mode() const {
	if (!modeWord)
		return std::nullopt;
	switch (const uint8_t code = static_cast<uint8_t>(*modeWord)) {
	case 0x15: // away
	case 0x16: return ModeCode::Low;
	case 0x17: return ModeCode::High;
	default:
		if (code >= 0x04 && code <= 0x0A)
			return ModeCode::High;
		if (code >= 0x0B && code <= 0x14)
			return ModeCode::Timer;
		return key(ModeCode{code}) ? std::optional(ModeCode{code}) : std::nullopt;
	}
}

std::optional<DeviceType> decodeDeviceType(Bytes d) {
	if (d.size() != 9)
		return std::nullopt;
	return DeviceType{d[2], d[3], d[4], d[5]};
}

bool isKnownStatusFormat(Bytes d) { return std::ranges::equal(d, kStatusFormat); }

std::optional<Status> decodeStatus(Bytes d) {
	if (d.size() != kStatusSize)
		return std::nullopt;
	Reader r(d);
	Status s;
	s.fault = r.byte();
	s.mode = OperatingMode{r.byte()};
	s.outsideTemperature = r.temperature();
	s.intakeTemperature = r.temperature();
	s.supplyFlow = r.word() / 10.0f;
	s.supplyTemperature = r.temperature();
	s.extractTemperature = r.temperature();
	s.exhaustTemperature = r.temperature();
	s.extractFlow = r.word() / 10.0f;
	s.fanSpeedRelative = r.byte() / 2.0f;
	s.fanSpeedAbsolute = r.byte() / 2.0f;
	s.controlHysteresis = r.byte();
	s.coolingTimer = r.byte();
	s.heatingTimer = r.byte();
	s.supplyMassFlow = r.word() / 100.0f;
	s.extractMassFlow = r.word() / 100.0f;
	s.bypassOpen = 100 - r.byte() / 2.0f;
	s.supplySetpoint = r.byte();
	s.frostHysteresis = r.byte() / 10.0f;
	s.frostValveSteps = r.word();
	s.frostHours = r.word();
	s.frostSpeedReduction = r.word();
	s.frostSampleTimer = r.word();
	s.fanSpeed = r.word();
	s.extractProbeHeated = r.temperature();
	s.supplyProbeHeated = r.temperature();
	s.flowSetpoint = r.word();
	s.adjusting = r.byte() != 0;
	s.fanCurrentRaw = r.word();
	s.fanCurrentSetpointRaw = r.word();
	if (const uint8_t humidity = r.byte(); humidity != kNoHumidity)
		s.humidity = humidity / 2.0f;
	if (const uint16_t co2 = r.word(); co2 != kNone)
		s.co2 = co2;
	return s;
}

std::optional<Counters> decodeCounters(Bytes d) {
	if (d.size() != 11 || d[0] != 5)
		return std::nullopt;
	return Counters{u16(d, 1) * 24u + u16(d, 3), u16(d, 5), u16(d, 7), u16(d, 9)};
}

std::optional<FaultCounts> decodeFaultCounts(Bytes d) {
	FaultCounts counts;
	if (d.size() != 1 + counts.size() || d[0] != counts.size())
		return std::nullopt;
	std::copy(d.begin() + 1, d.end(), counts.begin());
	return counts;
}

std::optional<std::vector<FaultRecord>> decodeFaultHistory(Bytes d) {
	constexpr size_t kEntry = 5;
	if (d.size() != 52)
		return std::nullopt;
	std::vector<FaultRecord> records;
	for (size_t i = 0; i < d[1] && 2 + (i + 1) * kEntry <= d.size(); i++)
		if (const uint8_t code = d[2 + i * kEntry]; faultText(code))
			records.push_back({code, u32(d, 3 + i * kEntry)});
	return records;
}

std::optional<DisplayContent> decodeDisplay(Bytes d) {
	if (d.size() != 16)
		return std::nullopt;
	DisplayContent c;
	const uint32_t flags = u32(d, 0);
	for (size_t i = 0; i < c.icons.size(); i++) {
		const uint32_t bits = flags >> kIconBits[i].bit & 3;
		c.icons[i] = bits & 2 ? DisplayContent::Icon::Blinking : bits & 1 ? DisplayContent::Icon::On : DisplayContent::Icon::Off;
	}
	c.ledColour = d[4];
	c.ledPattern = d[5];
	c.value = Datatype{d[10]}.decode(u32(d, 6));
	std::copy(d.begin() + 11, d.end(), c.text.begin());
	return c;
}

std::optional<std::pair<uint8_t, Setting>> decodeSetting(Bytes d) {
	if (d.size() != 19 || d[17] >= kSettingCount)
		return std::nullopt;
	const Datatype type{d[16]};
	Setting s;
	s.known = type.width() != 0;
	s.datatype = type;
	s.value = type.decode(u32(d, 0));
	s.low = type.decode(u32(d, 4));
	s.high = type.decode(u32(d, 8));
	s.step = type.decode(u32(d, 12));
	return std::pair{d[17], s};
}

} // namespace hru
