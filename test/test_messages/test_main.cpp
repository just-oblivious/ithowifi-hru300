// SPDX-License-Identifier: GPL-3.0-or-later
// Building and decoding messages. The frames were recorded on a real unit or in simulation.
#include <jobs.h>
#include <unity.h>

#include "../hex.h"

using namespace hru;

void setUp() {}
void tearDown() {}

static void sameFrame(const char *expected, const Frame &frame) { TEST_ASSERT_EQUAL_STRING(expected, hex(frame).c_str()); }

static void test_frames() {
	const auto raw = hex("82 80 90 E0 04 00 8A");
	TEST_ASSERT_TRUE(Frame::parse(raw).has_value());
	sameFrame("82 80 90 E0 04 00 8A", jobs::query(cls::kDeviceType));
	for (size_t i = 0; i < raw.size(); i++) {
		auto damaged = raw;
		damaged[i] ^= 0x10;
		TEST_ASSERT_FALSE(Frame::parse(damaged).has_value());
	}
	TEST_ASSERT_FALSE(Frame::parse(Bytes(raw).first(6)).has_value());
	TEST_ASSERT_FALSE(Frame::parse({}).has_value());
	const std::vector<uint8_t> tooMuch(Frame::kMaxData + 1);
	TEST_ASSERT_FALSE(Frame::build(kFan, cls::kStatus, Type::Query, tooMuch).has_value());
}

static void test_datatypes() {
	const auto roundTrip = [](uint8_t code, uint32_t raw, double value) {
		TEST_ASSERT_DOUBLE_WITHIN(1e-9, value, Datatype{code}.decode(raw));
		TEST_ASSERT_EQUAL_HEX32(raw, Datatype{code}.encode(value).value());
	};
	roundTrip(0x91, 0xFFE2, -3.0);
	roundTrip(0x92, 0x07D3, 20.03);
	roundTrip(0x0F, 90, 45);
	roundTrip(0x10, 1950, 1950);
	roundTrip(0x5B, 24, 1.5);
	roundTrip(0x20, 600, 600);
	TEST_ASSERT_FALSE(Datatype{0x00}.encode(256).has_value());
	TEST_ASSERT_FALSE(Datatype{0x00}.encode(-1).has_value());
	TEST_ASSERT_FALSE(Datatype{0x91}.encode(3276.8).has_value());
	TEST_ASSERT_FALSE(Datatype{0x91}.encode(NAN).has_value());
	TEST_ASSERT_FALSE(Datatype{0x60}.encode(1).has_value());
}

static void test_tunnel() {
	const Register high[] = {{reg::kMode, 0x0403}}, demand[] = {{reg::kDemand, 45}}, automatic[] = {{reg::kMode, 0x0718}};
	sameFrame("82 80 CF 3A 05 0A 02 03 66 01 A0 2E 04 03 1C CE BB", reportRegisters(node::kLiving, high));
	sameFrame("82 80 CF 3A 05 0A 02 03 66 01 A0 28 00 2D 7E 13 F4", reportRegisters(node::kLiving, demand));
	sameFrame("82 80 CF 3A 05 0A 02 04 66 01 A0 28 00 2D 08 D3 A9", reportRegisters(node::kSleeping, demand));
	sameFrame("82 80 CF 3A 05 0A 02 04 66 01 A0 2E 07 18 2A F5 6D", reportRegisters(node::kSleeping, automatic));
	sameFrame("80 80 CF 3A 05 0C 02 03 10 A0 2E 00 01 02 04 03 5B B5 E9", writeRegister(node::kLiving, reg::kMode, 0x0403));
	sameFrame("80 80 CF 3A 05 0C 02 04 10 A0 2E 00 01 02 07 18 3D 7E 25", writeRegister(node::kSleeping, reg::kMode, 0x0718));
	sameFrame("80 80 CF 3A 05 09 02 03 03 A0 28 00 07 A7 E2 89", readRegisters(node::kLiving, reg::kDemand, 7));

	const auto answer = Rtu::parse(*Frame::parse(hex("82 80 CF 3A 05 14 02 03 03 0E 00 00 FF FF 00 00 7F C0 00 00 7F C0 03 18 B4 0D 6E")));
	TEST_ASSERT_TRUE(answer.has_value());
	TEST_ASSERT_EQUAL(node::kLiving, answer->node);
	TEST_ASSERT_TRUE(answer->is(Function::Read));
	TEST_ASSERT_EQUAL_HEX16(0x0318, u16(answer->body, 13));

	auto badCrc = hex("82 80 CF 3A 05 09 02 03 10 A0 2E 00 01 42 22 9F");
	TEST_ASSERT_TRUE(Rtu::parse(*Frame::parse(badCrc)).has_value());
	badCrc[13]++;
	badCrc[15]--; // the checksum of the frame is right again
	TEST_ASSERT_FALSE(Rtu::parse(*Frame::parse(badCrc)).has_value());
}

static void test_commands() {
	sameFrame("82 80 CF 30 04 01 05 F5", jobs::overrideQuery(5));
	sameFrame("82 80 CF 30 06 13 05 00 00 00 32 00 00 00 00 00 00 00 00 00 00 00 00 00 01 AE", jobs::overrideWrite(5, 50, true));
	sameFrame("82 80 CF 30 06 13 05 00 00 FF E2 00 00 00 00 00 00 00 00 00 00 00 00 00 01 FF", jobs::overrideWrite(5, 0xFFE2, true));
	sameFrame("82 80 CF 30 06 13 00 00 00 02 58 00 00 00 00 00 00 00 00 00 00 00 00 00 01 8B", jobs::overrideWrite(0, 600, true));
	sameFrame("82 80 CF 30 06 13 05 00 00 00 00 00 00 00 00 00 00 00 00 00 00 00 00 00 00 E1", jobs::overrideWrite(5, 50, false));
	sameFrame("82 80 CF 33 06 1D 04 00 00 00 00 01 00 00 00 00 00 00 00 01 00 00 00 01 0C 43 4C 45 41 4E 20 20 20 20 20 C3",
		jobs::filterReset(FilterAction::Cleaned));
	sameFrame("82 80 CF 33 06 1D 04 01 00 00 00 01 00 00 00 00 00 00 00 01 00 00 00 01 0C 4E 45 57 20 20 20 20 20 20 20 FB",
		jobs::filterReset(FilterAction::Replaced));
}

static void test_status() {
	const auto s = decodeStatus(hex("00 04 03 E8 02 62 0F CD 08 22 08 2E 05 50 07 21 72 91 00 00 0C C7 4D 57 72 C8 "
									"13 00 05 78 00 00 00 00 00 00 06 AE 0A 56 03 E8 00 00 00 1E 9A 00 00 FF 02 27"));
	TEST_ASSERT_TRUE(s.has_value());
	TEST_ASSERT_EQUAL_STRING("heat_recovery", key(s->mode));
	TEST_ASSERT_FLOAT_WITHIN(0.001, 10.0, s->outsideTemperature.value());
	TEST_ASSERT_FLOAT_WITHIN(0.001, 6.1, s->intakeTemperature.value());
	TEST_ASSERT_FLOAT_WITHIN(0.01, 404.5, s->supplyFlow);
	TEST_ASSERT_FLOAT_WITHIN(0.001, 0, s->bypassOpen);
	TEST_ASSERT_EQUAL(19, s->supplySetpoint);
	TEST_ASSERT_EQUAL(1400, s->frostValveSteps);
	TEST_ASSERT_EQUAL(1710, s->fanSpeed);
	TEST_ASSERT_EQUAL(7834, s->fanCurrentRaw);
	TEST_ASSERT_FALSE(s->humidity.has_value());
	TEST_ASSERT_EQUAL(551, s->co2.value());
	TEST_ASSERT_FALSE(decodeStatus(hex("00 04")).has_value());
	const auto broken = decodeStatus(hex("34 06 03 E8 80 00 00 00 08 22 08 2E 05 50 07 21 72 91 00 00 00 00 4D 57 72 C8 "
										 "13 00 05 78 00 00 00 00 00 00 06 AE 0A 56 03 E8 00 00 00 1E 9A 00 00 FF 02 27"));
	TEST_ASSERT_FALSE(broken->intakeTemperature.has_value());
	TEST_ASSERT_FLOAT_WITHIN(0.001, 20.82, broken->supplyTemperature.value());
	TEST_ASSERT_TRUE(isKnownStatusFormat(hex("00 00 92 92 11 92 92 92 11 0F 0F 00 00 00 12 12 0F 00 01 10 10 10 10 10 92 92 10 00 10 10 0F 10")));
	TEST_ASSERT_FALSE(isKnownStatusFormat(hex("00 00 92 92")));
}

static void test_other_replies() {
	const auto device = decodeDeviceType(hex("00 01 07 01 0B 0A 00 00 02"));
	TEST_ASSERT_TRUE(device && device->isSupported() && device->isTested());
	const auto older = decodeDeviceType(hex("00 01 07 01 0B 09 00 00 02"));
	TEST_ASSERT_TRUE(older->isSupported() && !older->isTested());
	TEST_ASSERT_FALSE(decodeDeviceType(hex("00 01 07 04 0B 0A 00 00 02"))->isSupported());

	const auto counters = decodeCounters(hex("05 00 02 00 03 00 5A 00 01 03 E8"));
	TEST_ASSERT_EQUAL(51, counters->runTime);
	TEST_ASSERT_EQUAL(90, counters->filterDays);
	TEST_ASSERT_EQUAL(1, counters->filterCleanings);
	TEST_ASSERT_FALSE(decodeCounters(hex("04 00 02 00 03 00 5A 00 01 03 E8")).has_value());

	// Three records, and the remains of another message.
	const auto history = decodeFaultHistory(hex("00 03 34 0A 33 21 5D 34 0A 31 B6 13 01 0A 31 B6 13 00 00 00 00 00 00 00 00 00 "
												"00 FF FF FF FF FF FF FF 00 64 FF FF 28 08 FF FF FF FF 00 00 FF FF 7F FF FF FF"));
	TEST_ASSERT_EQUAL(3, history->size());
	TEST_ASSERT_EQUAL_STRING("B02", faultText(history->at(0).code));
	TEST_ASSERT_EQUAL_UINT32(0x0A33215D, history->at(0).seconds);
	TEST_ASSERT_EQUAL_STRING("W01", faultText(history->at(2).code));

	const auto display = decodeDisplay(hex("40 00 00 04 04 01 00 00 00 D7 01 41 55 54 4F 00"));
	TEST_ASSERT_TRUE(display->icons[1] == DisplayContent::Icon::On); // the filter
	TEST_ASSERT_TRUE(display->icons[11] == DisplayContent::Icon::On); // bar 1
	TEST_ASSERT_EQUAL_DOUBLE(21.5, display->value);
	TEST_ASSERT_EQUAL_STRING("AUTO", display->text.data());
}

static void test_overrides() {
	Settings settings;
	const OverrideInfo &valve = *findOverride(17), &bypass = *findOverride(18), &speed = *findOverride(13), &intake = *findOverride(5);
	TEST_ASSERT_FALSE(encodeOverride(valve, 50, settings).has_value()); // the closed position is not known
	TEST_ASSERT_FALSE(encodeOverride(speed, 800, settings).has_value());
	settings[13] = {true, Datatype{0x90}, 1400, 0, 1900, 1};
	settings[53] = {true, Datatype{0x10}, 2800, 0, 3000, 1};
	TEST_ASSERT_EQUAL(147, encodeOverride(valve, 0, settings).value());
	TEST_ASSERT_EQUAL(0, encodeOverride(valve, 100, settings).value());
	TEST_ASSERT_EQUAL(200, encodeOverride(bypass, 0, settings).value());
	TEST_ASSERT_EQUAL(0, encodeOverride(bypass, 100, settings).value());
	TEST_ASSERT_FALSE(encodeOverride(bypass, 101, settings).has_value());
	TEST_ASSERT_FALSE(encodeOverride(speed, 299, settings).has_value());
	TEST_ASSERT_FALSE(encodeOverride(speed, 2801, settings).has_value());
	TEST_ASSERT_EQUAL_HEX32(0xFFE2, encodeOverride(intake, -3, settings).value());
	TEST_ASSERT_FALSE(encodeOverride(intake, -20.1, settings).has_value());
	TEST_ASSERT_FALSE(encodeOverride(intake, 70.1, settings).has_value());
}

static void test_mode_codes() {
	const auto mode = [](uint16_t word) {
		Zone z;
		z.modeWord = word;
		return z.mode();
	};
	TEST_ASSERT_TRUE(mode(0x0318) == ModeCode::Auto);
	TEST_ASSERT_TRUE(mode(0xFF03) == ModeCode::High);
	TEST_ASSERT_TRUE(mode(0x010D) == ModeCode::Timer);
	TEST_ASSERT_FALSE(mode(0x01FF).has_value());
}

int main() {
	UNITY_BEGIN();
	RUN_TEST(test_frames);
	RUN_TEST(test_datatypes);
	RUN_TEST(test_tunnel);
	RUN_TEST(test_commands);
	RUN_TEST(test_status);
	RUN_TEST(test_other_replies);
	RUN_TEST(test_overrides);
	RUN_TEST(test_mode_codes);
	return UNITY_END();
}
