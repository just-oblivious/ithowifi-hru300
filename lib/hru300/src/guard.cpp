// SPDX-License-Identifier: GPL-3.0-or-later
#include "guard.h"

namespace hru {

namespace {

constexpr size_t kLongData = 19; // settings and overrides
constexpr size_t kMenuData = 29;
constexpr uint8_t kZoneMenu = 3, kFilterMenu = 4;
constexpr uint16_t kExportSettings = 0x4F38; // halts the fan, although it is a query
constexpr uint16_t kFirmwareBlock = 0x4F35, kBootloader = 0x4F36, kApplication = 0x4F37;
constexpr uint16_t kRestart = 0x4ABC, kTelegram = 0x4F40; // the fan takes neither as a query, but nobody needs to ask
constexpr uint16_t kMaxRead = 16; // registers, the most that the client reads at once

Refusal checkRegister(uint8_t node, uint16_t number, uint16_t value) {
	if (!node::isZone(node))
		return Refusal::Register;
	switch (number) {
	case reg::kMode: return isSafeMode(static_cast<uint8_t>(value)) ? Refusal::None : Refusal::Mode;
	case reg::kDemand: return value <= 100 || value == kNone ? Refusal::None : Refusal::Demand;
	case reg::kTimer: return value <= 30 ? Refusal::None : Refusal::Timer;
	default: return Refusal::Register;
	}
}

Refusal checkQuery(const Frame &f) {
	switch (f.messageClass()) {
	case kExportSettings:
	case kFirmwareBlock:
	case kBootloader:
	case kApplication:
	case kRestart:
	case kTelegram:
	case cls::kTunnel: return Refusal::Message;
	case cls::kSetting: return f.data().size() == kLongData ? Refusal::None : Refusal::Message;
	case cls::kOverride: return f.data().size() == 1 ? Refusal::None : Refusal::Message;
	case cls::kMenu: // reading the zone menu starts the zone set-up
		return f.data().size() == 2 && f.data()[0] != kZoneMenu ? Refusal::None : Refusal::Message;
	default: return Refusal::None;
	}
}

Refusal checkSetting(Bytes d, const Settings &settings) {
	if (d.size() != kLongData)
		return Refusal::Message;
	const uint8_t index = d[17];
	const SettingInfo *info = findSetting(index);
	if (!info || !info->writable)
		return Refusal::Setting;
	const Setting &s = settings[index];
	return s.accepts(s.datatype.decode(u32(d, 0))) ? Refusal::None : Refusal::SettingRange;
}

Refusal checkOverride(Bytes d, const Settings &settings) {
	if (d.size() != kLongData || d[18] > 1)
		return Refusal::Message;
	const bool on = d[18];
	const uint32_t raw = u32(d, 1);
	if (d[0] == kHoldItem)
		return !on || (raw >= kMinHold && raw <= kMaxHold) ? Refusal::None : Refusal::HoldTime;
	const OverrideInfo *info = findOverride(d[0]);
	if (!info)
		return Refusal::OverrideItem;
	return !on || overrideInRange(*info, raw, settings) ? Refusal::None : Refusal::OverrideRange;
}

Refusal checkChange(const Frame &f, const Settings &settings) {
	const Bytes d = f.data();
	switch (f.messageClass()) {
	case cls::kSetting: return checkSetting(d, settings);
	case cls::kOverride: return checkOverride(d, settings);
	case cls::kFaultCounts: return d.size() == 7 ? Refusal::None : Refusal::Message;
	case cls::kFaultHistory: return d.empty() ? Refusal::None : Refusal::Message;
	case cls::kMenu:
		return d.size() == kMenuData && d[0] == kFilterMenu && d[1] <= 1 ? Refusal::None : Refusal::Message;
	default: return Refusal::Message;
	}
}

Refusal checkReport(const Frame &f) {
	const auto rtu = Rtu::parse(f);
	if (!rtu || !rtu->is(Function::Report) || rtu->body.empty() || rtu->body[0] == 0 ||
		rtu->body.size() != 1u + 4u * rtu->body[0])
		return Refusal::Message;
	for (size_t at = 1; at < rtu->body.size(); at += 4)
		if (const Refusal r = checkRegister(rtu->node, u16(rtu->body, at), u16(rtu->body, at + 2)); r != Refusal::None)
			return r;
	return Refusal::None;
}

Refusal checkBridge(const Frame &f) {
	const auto rtu = Rtu::parse(f);
	if (!rtu)
		return Refusal::Message;
	if (rtu->is(Function::Read))
		return rtu->body.size() == 4 && u16(rtu->body, 2) >= 1 && u16(rtu->body, 2) <= kMaxRead ? Refusal::None : Refusal::Message;
	if (!rtu->is(Function::Write) || rtu->body.size() != 7 || u16(rtu->body, 2) != 1 || rtu->body[4] != 2)
		return Refusal::Message;
	return checkRegister(rtu->node, u16(rtu->body, 0), u16(rtu->body, 5));
}

} // namespace

bool isSafeMode(uint8_t code) {
	switch (code) {
	case 0x01: // low
	case 0x02: // medium
	case 0x03: // high
	case 0x0D: // timer
	case 0x18: // auto
	case 0x19: // auto-night
		return true;
	default: return false;
	}
}

Refusal check(const Frame &frame, const Settings &settings) {
	if (frame.source() != kDisplay)
		return Refusal::Address;
	if (frame.dest() == kDisplay)
		return checkBridge(frame);
	if (frame.dest() != kFan)
		return Refusal::Address;
	switch (static_cast<Type>(frame.type())) {
	case Type::Query: return checkQuery(frame);
	case Type::Report: return checkReport(frame);
	case Type::Change: return checkChange(frame, settings);
	}
	return Refusal::Message; // the fan looks at two bits of the type, so it would take other numbers for one of these
}

const char *text(Refusal refusal) {
	switch (refusal) {
	case Refusal::None: return "";
	case Refusal::Address: return "wrong address";
	case Refusal::Message: return "message not allowed";
	case Refusal::Override: return "overrides can only be changed with the command for overrides, because the add-on counts them";
	case Refusal::Setting: return "setting can't be changed";
	case Refusal::SettingRange: return "setting out of range or between two steps, or range not known yet";
	case Refusal::OverrideItem: return "unsupported override";
	case Refusal::OverrideRange: return "override out of range";
	case Refusal::HoldTime: return "hold time out of range";
	case Refusal::Register: return "register can't be written";
	case Refusal::Mode: return "mode not allowed";
	case Refusal::Demand: return "demand out of range";
	case Refusal::Timer: return "timer out of range";
	}
	return "";
}

bool isAllowedWhilePairing(const Frame &frame) {
	return frame.dest() == kFan && (frame.messageClass() == cls::kOverride || frame.is(cls::kStatus, Type::Query));
}

} // namespace hru
