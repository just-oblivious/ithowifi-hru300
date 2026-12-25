// SPDX-License-Identifier: GPL-3.0-or-later
// The check that every outgoing frame has to pass.
#include <guard.h>
#include <jobs.h>
#include <unity.h>

#include "../hex.h"

using namespace hru;

static Settings settings;

void setUp() {
	settings = {};
	settings[0] = {true, Datatype{0x10}, 1000, 0, 2300, 1};
	settings[45] = {true, Datatype{0x00}, 1, 0, 255, 1};
	settings[53] = {true, Datatype{0x10}, 2800, 0, 3000, 1};
}
void tearDown() {}

static void expect(Refusal expected, const Frame &frame) {
	TEST_ASSERT_EQUAL_STRING_MESSAGE(text(expected), text(check(frame, settings)), hex(frame).c_str());
}

static Frame message(uint8_t dest, uint16_t messageClass, Type type, const std::string &data = "") {
	return *Frame::build(dest, messageClass, type, hex(data));
}

static void test_settings() {
	expect(Refusal::None, jobs::settingWrite(0, 1200));
	expect(Refusal::SettingRange, jobs::settingWrite(0, 2301));
	expect(Refusal::SettingRange, jobs::settingWrite(1, 1200)); // not read yet
	expect(Refusal::Setting, jobs::settingWrite(45, 1));         // read only
	for (uint8_t index : {14, 17, 25, 28, 36, 44, 46, 49, 57, 81, 110, 255})
		expect(Refusal::Setting, jobs::settingWrite(index, 1));
	expect(Refusal::None, jobs::settingQuery(200));
}

static void test_overrides() {
	expect(Refusal::None, jobs::overrideWrite(kHoldItem, 600, true));
	expect(Refusal::None, jobs::overrideWrite(kHoldItem, 0, false));
	expect(Refusal::HoldTime, jobs::overrideWrite(kHoldItem, 0, true)); // would never end
	expect(Refusal::HoldTime, jobs::overrideWrite(kHoldItem, 3601, true));
	expect(Refusal::None, jobs::overrideWrite(5, 50, true));
	expect(Refusal::OverrideRange, jobs::overrideWrite(5, 701, true));
	expect(Refusal::OverrideRange, jobs::overrideWrite(5, 0xFFFFC000, true));
	expect(Refusal::OverrideRange, jobs::overrideWrite(13, 0, true)); // stops the fan
	expect(Refusal::OverrideRange, jobs::overrideWrite(18, 201, true));
	for (uint8_t item : {4, 9, 10, 11, 12, 14, 15, 16, 21, 22, 23, 24, 25, 32, 33, 255})
		expect(Refusal::OverrideItem, jobs::overrideWrite(item, 1, true));
}

static void test_zones() {
	for (int code = 0; code < 256; code++) {
		const bool allowed = code == 0x01 || code == 0x02 || code == 0x03 || code == 0x0D || code == 0x18 || code == 0x19;
		const Register mode[] = {{reg::kMode, static_cast<uint16_t>(0x0500 | code)}};
		expect(allowed ? Refusal::None : Refusal::Mode, reportRegisters(node::kLiving, mode));
		expect(allowed ? Refusal::None : Refusal::Mode, writeRegister(node::kLiving, reg::kMode, mode[0].value));
	}
	const auto report = [](uint8_t node, uint16_t number, uint16_t value) {
		const Register r[] = {{number, value}};
		return reportRegisters(node, r);
	};
	expect(Refusal::None, report(node::kHouse, reg::kDemand, 100));
	expect(Refusal::Demand, report(node::kHouse, reg::kDemand, 101));
	expect(Refusal::Timer, report(node::kHouse, reg::kTimer, 31));
	expect(Refusal::Register, report(node::kLiving, reg::kZoneSetup, 0));
	expect(Refusal::Register, report(node::kBridge, reg::kMode, 0x0118));
	expect(Refusal::Register, report(6, reg::kDemand, 10));
	expect(Refusal::Register, writeRegister(node::kLiving, 0xA000, 1));
	const Register secondIsBad[] = {{reg::kDemand, 10}, {reg::kMode, 0x0100}};
	expect(Refusal::Mode, reportRegisters(node::kLiving, secondIsBad));
	expect(Refusal::None, readRegisters(node::kLiving, reg::kZoneSetup, 1));
}

static void test_messages() {
	expect(Refusal::None, message(kFan, cls::kStatus, Type::Query));
	expect(Refusal::Message, message(kFan, 0x4F38, Type::Query));
	expect(Refusal::None, message(kFan, cls::kMenu, Type::Query, "04 00"));
	expect(Refusal::Message, message(kFan, cls::kMenu, Type::Query, "03 00")); // starts the zone set-up
	expect(Refusal::Message, message(kFan, cls::kMenu, Type::Change, "04 00"));
	expect(Refusal::Message, message(kFan, cls::kCounters, Type::Change, "05 00 01 00 01 00 01 00 01 00 01"));
	expect(Refusal::Message, message(kFan, 0x4F37, Type::Change, "01"));
	expect(Refusal::Message, message(kFan, cls::kTunnel, Type::Report, "02 03 66"));
	expect(Refusal::Message, message(kDisplay, cls::kStatus, Type::Query));
	expect(Refusal::Address, message(0x40, cls::kStatus, Type::Query));
	expect(Refusal::Message, message(kFan, cls::kStatus, static_cast<Type>(12)));
	expect(Refusal::None, jobs::filterReset(FilterAction::Cleaned));
	// The fan and the service tool have addresses of their own.
	expect(Refusal::Address, *Frame::parse(hex("82 B0 A4 01 04 00 25")));
}

int main() {
	UNITY_BEGIN();
	RUN_TEST(test_settings);
	RUN_TEST(test_overrides);
	RUN_TEST(test_zones);
	RUN_TEST(test_messages);
	return UNITY_END();
}
