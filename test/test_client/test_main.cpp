// SPDX-License-Identifier: GPL-3.0-or-later
// The client against a small scripted unit. It covers what is hard to simulate, such as a restart.
#include <algorithm>
#include <client.h>
#include <jobs.h>
#include <map>
#include <unity.h>

#include "../hex.h"

using namespace hru;

namespace {

Frame fromUnit(uint8_t dest, uint8_t source, uint16_t messageClass, std::vector<uint8_t> data) {
	std::vector<uint8_t> raw{dest, source, static_cast<uint8_t>(messageClass >> 8 | 0x80), static_cast<uint8_t>(messageClass), 5,
							 static_cast<uint8_t>(data.size())};
	raw.insert(raw.end(), data.begin(), data.end());
	raw.push_back(checksum(raw));
	return *Frame::parse(raw);
}

Frame tunnel(uint8_t dest, uint8_t source, std::vector<uint8_t> rtu) {
	const uint16_t crc = crc16(rtu);
	rtu.insert(rtu.begin(), 2);
	rtu.push_back(static_cast<uint8_t>(crc));
	rtu.push_back(static_cast<uint8_t>(crc >> 8));
	return fromUnit(dest, source, cls::kTunnel, rtu);
}

struct Unit : Host {
	Client client{*this};
	uint64_t ms = 0;
	bool fanRuns = true;
	bool duoZone = true;
	uint8_t version = 10; // of the fan's firmware
	bool reading = false; // without Duo Zone: the fan's last request is a read, so it stores an answer about the house there
	int harmful = 0;      // the add-on's reads of the house at such a moment
	bool bridgeAnswers = true;
	bool busStuck = false; // no message goes out
	bool fanAsks = true;   // after its start, the fan answers for some seconds before it asks for its nodes
	bool bridgeSilent = false; // it doesn't answer the fan either
	int dropReplies = 0; // the fan's next replies that get lost
	std::map<std::pair<int, int>, uint16_t> registers;
	std::map<uint8_t, uint32_t> settings{{13, 1400}, {53, 2250}, {5, 200}};
	std::map<uint8_t, std::pair<uint32_t, bool>> overrides;
	int count = -2;
	std::vector<Frame> sent;
	std::vector<Result> results;
	std::vector<std::pair<uint64_t, Frame>> pending;

	Unit() {
		for (int n = node::kHouse; n <= node::kSleeping; n++) {
			for (int r = reg::kDemand; r <= reg::kTimer; r++)
				registers[{n, r}] = 0;
			registers[{n, reg::kMode}] = 0x0118;
		}
		client.allowOverridesAndSettings(true);
	}

	void later(Frame f, uint64_t delay = 5) { pending.emplace_back(ms + delay, f); }

	bool send(const Frame &f) override {
		if (busStuck)
			return false;
		sent.push_back(f);
		later(f, 0); // the sniffer sees it
		if (const auto rtu = Rtu::parse(f); rtu && !duoZone && reading && rtu->node == node::kHouse && rtu->is(Function::Read))
			harmful++;
		if (f.dest() == kDisplay)
			bridge(f);
		else if (fanRuns)
			fan(f);
		return true;
	}
	void onResult(const Result &r) override { results.push_back(r); }
	void onChange(Part) override {}

	void reply(uint16_t messageClass, std::vector<uint8_t> data) {
		if (dropReplies)
			dropReplies--;
		else
			later(fromUnit(kDisplay, kFan, messageClass, data));
	}

	void fan(const Frame &f) {
		const Bytes d = f.data();
		std::vector<uint8_t> data(d.begin(), d.end());
		const bool change = f.type() == 6;
		const auto put = [&](size_t at, uint32_t v) {
			for (int i = 0; i < 4; i++)
				data[at + i] = static_cast<uint8_t>(v >> (24 - 8 * i));
		};
		switch (f.messageClass()) {
		case cls::kDeviceType: return reply(cls::kDeviceType, {0, 1, 7, 1, 11, version, 0, 0, 2});
		case cls::kSetting:
			if (change)
				settings[data[17]] = u32(d, 0);
			put(0, settings[data[17]]);
			put(8, 3000);
			put(12, 1);
			data[16] = 0x10;
			return reply(cls::kSetting, data);
		case cls::kOverride: {
			if (change && d[0] == 0 && !d[18]) {
				count = 0;
				for (auto &[item, o] : overrides)
					o.second = false;
			} else if (change) {
				if (d[0])
					count += d[18] ? 1 : -1;
				overrides[d[0]] = {u32(d, 1), d[0] && d[18]};
			}
			const uint8_t item = d[0];
			data.assign(19, 0);
			data[0] = item;
			uint32_t value = overrides[item].first;
			bool on = overrides[item].second;
			if (item == 0) {
				on = std::ranges::any_of(overrides, [](const auto &o) { return o.second.second; });
				value -= count > 0 ? static_cast<uint32_t>(ms / 1000 % 60) : 0;
			}
			put(1, value);
			data[18] = on;
			return reply(cls::kOverride, data);
		}
		default: return reply(f.messageClass(), {});
		}
	}

	void bridge(const Frame &f) {
		const auto rtu = Rtu::parse(f);
		if (!rtu || !bridgeAnswers || bridgeSilent)
			return;
		const uint16_t first = u16(rtu->body, 0), n = u16(rtu->body, 2);
		std::vector<uint8_t> out{rtu->node, rtu->function};
		if (rtu->is(Function::Read)) {
			out.push_back(static_cast<uint8_t>(2 * n));
			for (int r = first; r < first + n; r++) {
				const uint16_t v = registers[{rtu->node, r}];
				out.push_back(static_cast<uint8_t>(v >> 8));
				out.push_back(static_cast<uint8_t>(v));
			}
		} else {
			registers[{rtu->node, first}] = u16(rtu->body, 5);
			out.insert(out.end(), rtu->body.begin(), rtu->body.begin() + 4);
		}
		later(tunnel(kFan, kDisplay, out), 4);
	}

	void remote(uint8_t node, uint16_t number, uint16_t value) {
		registers[{node, number}] = value;
		later(tunnel(kFan, kDisplay,
			{node, 0x66, 1, static_cast<uint8_t>(number >> 8), static_cast<uint8_t>(number), static_cast<uint8_t>(value >> 8), static_cast<uint8_t>(value)}));
	}

	// Without Duo Zone: only the house, and then a pause. The simulated unit does the same.
	void pollHouse() {
		const uint64_t at = ms % 1000;
		if (at == 0) {
			later(tunnel(kDisplay, kFan, {node::kHouse, 0x10, 0xA4, 0x10, 0, 1, 2, 0, 0}), 0);
			later(tunnel(kFan, kDisplay, {node::kHouse, 0x10, 0xA4, 0x10, 0, 1}), 6);
		}
		reading |= at == 60;
		reading &= at != 0;
		if (at != 60 && at != 90)
			return;
		later(tunnel(kDisplay, kFan, {node::kHouse, 3, 0xA0, 0x3A, 0, 1}), 0);
		later(tunnel(kFan, kDisplay, {node::kHouse, 3, 2, 0, 0x18}), 6);
	}

	void run(double seconds) {
		for (const uint64_t end = ms + static_cast<uint64_t>(seconds * 1000); ms < end; ms++) {
			if (fanRuns && fanAsks && !duoZone)
				pollHouse();
			else if (fanRuns && fanAsks && ms % 150 == 0) { // the fan goes through its nodes, four messages each
				const uint8_t node = static_cast<uint8_t>(node::kHouse + ms / 600 % 3);
				later(tunnel(kDisplay, kFan, {node, 0x10, 0xA4, 0x10, 0, 1, 2, 0, 0}), 0);
				if (!bridgeSilent)
					later(tunnel(kFan, kDisplay, {node, 0x10, 0xA4, 0x10, 0, 1}), 6);
			}
			std::vector<Frame> now;
			std::erase_if(pending, [&](const auto &p) {
				if (p.first <= ms)
					now.push_back(p.second);
				return p.first <= ms;
			});
			for (const Frame &f : now)
				client.onFrame(f, ms * kMillisecond);
			client.tick(ms * kMillisecond);
		}
	}

	Outcome outcome(uint32_t id, double limit = 60) {
		for (double t = 0; t < limit; t += 0.1) {
			run(0.1);
			for (const Result &r : results)
				if (r.id == id)
					return r.outcome;
		}
		TEST_FAIL_MESSAGE("no result");
		return Outcome::Refused;
	}

	// The fan alone starts again. It forgets its overrides, answers after 1.7 s, and asks for its nodes after 6.8 s.
	void restartFan() {
		fanRuns = fanAsks = false;
		overrides.clear();
		count = -2;
		restartedAt = ms;
	}
	void runStart(double seconds) {
		for (const uint64_t end = ms + static_cast<uint64_t>(seconds * 1000); ms < end;) {
			fanRuns = ms - restartedAt >= 1700;
			fanAsks = ms - restartedAt >= 6800;
			run(0.001);
		}
	}
	uint64_t restartedAt = 0;

	void setUpZones(bool on) {
		later(tunnel(kDisplay, kFan, {node::kLiving, 0x10, 0xA4, 0x82, 0, 1, 2, 0, static_cast<uint8_t>(on ? 0 : 1)}));
		run(0.1);
		TEST_ASSERT_EQUAL(on, client.state().inSetup());
	}

	// What a remote does to start a timer: the bridge reports the mode of the zone, and the remote its minutes.
	void startTimer(uint8_t zone, uint8_t remote, uint8_t minutes, bool minutesFirst = false) {
		const uint16_t word = static_cast<uint16_t>((registers[{zone, reg::kMode}] & 0xFF00) + 0x100 + 0x0D);
		const Register button[] = {{reg::kButton, 0x070D}, {reg::kButton + 1, minutes}};
		if (minutesFirst)
			later(reportRegisters(remote, button));
		else
			this->remote(zone, reg::kMode, word);
		run(1);
		if (minutesFirst)
			this->remote(zone, reg::kMode, word);
		else
			later(reportRegisters(remote, button));
		run(0.1);
	}

	size_t countSent(const Frame &f) const { return static_cast<size_t>(std::ranges::count(sent, f)); }
	bool isReady() const { return client.state().settings[53].known && client.state().zones[2].modeWord; }
	void start() {
		for (int i = 0; i < 600 && !isReady(); i++)
			run(0.1);
		TEST_ASSERT_TRUE(isReady());
	}
};

void expect(Outcome expected, Outcome actual) { TEST_ASSERT_EQUAL_STRING(key(expected), key(actual)); }

} // namespace

void setUp() {}
void tearDown() {}

static void test_mode_goes_to_bridge_and_fan() {
	Unit u;
	u.start();
	expect(Outcome::Done, u.outcome(u.client.setMode(node::kLiving, ModeCode::High)));
	TEST_ASSERT_EQUAL_HEX16(0x0203, (u.registers[{node::kLiving, reg::kMode}]));
	const Register mode[] = {{reg::kMode, 0x0203}};
	TEST_ASSERT_TRUE(u.countSent(reportRegisters(node::kLiving, mode)) >= 2);
	u.run(65); // the fan doesn't confirm a mode, so it gets the same one four times in all
	TEST_ASSERT_EQUAL(4, u.countSent(reportRegisters(node::kLiving, mode)));
	TEST_ASSERT_TRUE(u.client.state().zone(node::kLiving).source == Source::AddOn);
}

static void test_mode_that_the_fan_refuses() {
	Unit u;
	u.start();
	const uint32_t id = u.client.setMode(node::kLiving, ModeCode::AutoNight);
	const Register mode[] = {{reg::kMode, 0x0219}};
	while (!u.countSent(reportRegisters(node::kLiving, mode)))
		u.run(0.001);
	u.registers[{node::kLiving, reg::kMode}] = 0x0302; // written by the fan, but the sniffer missed it
	expect(Outcome::NotConfirmed, u.outcome(id));
	TEST_ASSERT_TRUE(u.client.state().zone(node::kLiving).mode() == ModeCode::Medium);
}

static void test_unconfirmed_mode_is_repeated_until_a_remote_changes_it() {
	Unit u;
	u.start();
	u.run(5);
	const uint32_t id = u.client.setMode(node::kLiving, ModeCode::High);
	while (u.countSent(writeRegister(node::kLiving, reg::kMode, 0x0203)) == 0) {
		u.run(0.001);
		if (u.sent.back() == writeRegister(node::kLiving, reg::kMode, 0x0203))
			u.pending.clear();
	}
	u.bridgeAnswers = false; // the first write is taken back, and the others get no answer
	u.registers[{node::kLiving, reg::kMode}] = 0x0118;
	expect(Outcome::NotConfirmed, u.outcome(id));
	const Register mode[] = {{reg::kMode, 0x0203}};
	TEST_ASSERT_TRUE(u.countSent(reportRegisters(node::kLiving, mode)) > 0); // the fan has it all the same
	u.bridgeAnswers = true;
	u.run(65);
	TEST_ASSERT_EQUAL_HEX16(0x0203, (u.registers[{node::kLiving, reg::kMode}]));
	TEST_ASSERT_TRUE(u.client.state().zone(node::kLiving).confirmed);

	u.remote(node::kLiving, reg::kMode, 0x0301);
	const size_t before = u.countSent(writeRegister(node::kLiving, reg::kMode, 0x0203));
	u.run(70);
	TEST_ASSERT_EQUAL_HEX16(0x0301, (u.registers[{node::kLiving, reg::kMode}]));
	TEST_ASSERT_EQUAL(before, u.countSent(writeRegister(node::kLiving, reg::kMode, 0x0203)));
	TEST_ASSERT_TRUE(u.client.state().zone(node::kLiving).source == Source::Remote);
}

static void test_demand_ends_after_the_limit_or_with_a_sensor() {
	Unit u;
	u.start();
	u.client.setDemandLimit(30 * kSecond);
	expect(Outcome::Sent, u.outcome(u.client.setDemand(node::kSleeping, 45)));
	TEST_ASSERT_EQUAL(45, u.client.state().zone(node::kSleeping).demand.value());
	u.run(32);
	TEST_ASSERT_EQUAL(0, u.client.state().zone(node::kSleeping).demand.value());
	const Register none[] = {{reg::kDemand, 0}};
	TEST_ASSERT_EQUAL(2, u.countSent(reportRegisters(node::kSleeping, none)));

	u.outcome(u.client.setDemand(node::kLiving, 60));
	u.remote(node::kLiving, reg::kDemand, 20);
	u.run(40);
	TEST_ASSERT_EQUAL(20, u.client.state().zone(node::kLiving).demand.value());
	TEST_ASSERT_EQUAL(0, u.countSent(reportRegisters(node::kLiving, none)));
}

static void test_fan_restart() {
	Unit u;
	u.start();
	u.run(91);
	expect(Outcome::Done, u.outcome(u.client.setOverrides({{18, 100}})));
	u.outcome(u.client.setDemand(node::kLiving, 45));
	u.fanRuns = false;
	u.run(10);
	u.overrides.clear();
	u.count = -2;
	u.fanRuns = true;
	u.sent.clear();
	u.run(10);
	TEST_ASSERT_FALSE(u.client.state().overrides[18].on);
	expect(Outcome::Refused, u.outcome(u.client.setOverrides({{18, 100}}))); // the valves are calibrating
	u.run(35);
	const Register demand[] = {{reg::kDemand, 45}};
	TEST_ASSERT_EQUAL(1, u.countSent(reportRegisters(node::kLiving, demand)));
}

static void test_waits_for_the_fan_after_a_power_cut() {
	Unit u;
	u.fanRuns = false;
	u.client.waitForFan(15 * kSecond);
	u.run(6);
	TEST_ASSERT_EQUAL(0, u.sent.size());
	u.fanRuns = true;
	u.start();
	Unit silent; // without a display, for example
	silent.fanRuns = false;
	silent.client.waitForFan(15 * kSecond);
	silent.run(15);
	TEST_ASSERT_EQUAL(0, silent.sent.size());
	silent.run(1);
	TEST_ASSERT_GREATER_THAN(0, silent.sent.size());
}

static void test_override_count_stays_right() {
	Unit u;
	u.start();
	const uint32_t id = u.client.setOverrides({{5, -3}, {3, 18}});
	expect(Outcome::Done, u.outcome(id));
	TEST_ASSERT_EQUAL(2, u.count);
	const uint32_t release = u.client.releaseOverride(5);
	while (!u.countSent(jobs::overrideWrite(5, 0, false))) {
		u.dropReplies = 0;
		u.run(0.001);
	}
	expect(Outcome::Done, u.outcome(release));
	TEST_ASSERT_EQUAL(1, u.count);
	expect(Outcome::Done, u.outcome(u.client.releaseOverride(5))); // it is off already
	TEST_ASSERT_EQUAL(1, u.count);
	expect(Outcome::Done, u.outcome(u.client.releaseOverrides()));
	TEST_ASSERT_EQUAL(0, u.count);
}

static void test_end_of_overrides_is_read_at_once() {
	Unit u;
	u.start();
	expect(Outcome::Done, u.outcome(u.client.setOverrides({{5, 5}}, 65)));
	u.run(20);
	u.reply(cls::kOverride, {0, 0, 0, 0, 3, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 1}); // 3 s left
	u.overrides[5].second = false;
	u.run(3);
	TEST_ASSERT_TRUE(u.client.state().overrides[5].on);
	u.run(3);
	TEST_ASSERT_FALSE(u.client.state().overrides[5].on);
}

static void test_override_without_countdown_is_released() {
	Unit u;
	u.start();
	u.overrides[3] = {180, true}; // by another program, with a wrong count
	u.overrides[0] = {600, false};
	u.count = -1;
	expect(Outcome::NotConfirmed, u.outcome(u.client.setOverrides({{5, 5}})));
	TEST_ASSERT_FALSE(u.overrides[3].second);
	TEST_ASSERT_FALSE(u.overrides[5].second);
	TEST_ASSERT_EQUAL(0, u.count);
}

static void test_lost_replies() {
	Unit u;
	u.start();
	u.run(5);
	u.dropReplies = 4;
	expect(Outcome::Done, u.outcome(u.client.writeSetting(5, 210)));
	TEST_ASSERT_EQUAL(210, u.settings[5]);
	u.fanRuns = false;
	expect(Outcome::NotConfirmed, u.outcome(u.client.writeSetting(5, 220)));
	TEST_ASSERT_EQUAL(210, u.settings[5]);
}

static void test_a_change_on_the_display_is_read() {
	Unit u;
	u.start();
	u.run(10);
	u.settings[5] = 190;
	std::vector<uint8_t> data(29);
	data[0] = 1;
	u.later(*Frame::build(kFan, cls::kMenu, Type::Change, data));
	u.run(5);
	TEST_ASSERT_EQUAL_DOUBLE(190, u.client.state().settings[5].value);
}

static void test_polls_without_a_reply_come_back() {
	Unit u;
	u.dropReplies = 12; // all tries of the first three polls
	u.start();
	TEST_ASSERT_TRUE(u.client.state().device.has_value());
	u.client.edit().settings[5] = {}; // as if its reply had been lost
	u.run(35);
	TEST_ASSERT_TRUE(u.client.state().settings[5].known);
}

static void test_silent_bridge_does_not_stop_the_rest() {
	Unit u;
	u.start();
	u.run(20);
	const Frame status = jobs::query(cls::kStatus);
	const auto longestGap = [&](int seconds) {
		int longest = 0, gap = 0;
		for (int i = 0; i < seconds; i++) {
			const size_t before = u.countSent(status);
			u.run(1);
			gap = u.countSent(status) > before ? 0 : gap + 1;
			longest = std::max(longest, gap);
		}
		return longest;
	};
	u.bridgeSilent = true;
	TEST_ASSERT_LESS_THAN(20, longestGap(300)); // normally 10 s
	TEST_ASSERT_TRUE(u.client.state().bridgeSilent);

	const uint64_t before = u.ms;
	expect(Outcome::NotConfirmed, u.outcome(u.client.setMode(node::kLiving, ModeCode::High)));
	TEST_ASSERT_LESS_THAN(5000, u.ms - before);
	expect(Outcome::Sent, u.outcome(u.client.setDemand(node::kLiving, 45), 2)); // only the fan gets a demand

	u.bridgeSilent = false;
	u.registers[{node::kLiving, reg::kZoneCo2}] = 900;
	u.run(10); // the zones are read again at once
	TEST_ASSERT_FALSE(u.client.state().bridgeSilent);
	TEST_ASSERT_EQUAL(900, u.client.state().zone(node::kLiving).co2.value_or(0));
	expect(Outcome::Done, u.outcome(u.client.setMode(node::kLiving, ModeCode::High)));
}

static void test_refusals() {
	Unit u;
	expect(Outcome::Refused, u.outcome(u.client.resetFilter(FilterAction::Cleaned), 0.2)); // the unit is not known yet
	u.start();
	expect(Outcome::Refused, u.outcome(u.client.setMode(node::kHouse, ModeCode::AutoNight)));
	expect(Outcome::Refused, u.outcome(u.client.setMode(node::kLiving, ModeCode{0x1A})));
	expect(Outcome::Refused, u.outcome(u.client.setTimer(node::kLiving, 15)));
	expect(Outcome::Refused, u.outcome(u.client.setDemand(node::kLiving, 101)));
	expect(Outcome::Refused, u.outcome(u.client.setDemand(5, 10)));
	expect(Outcome::Refused, u.outcome(u.client.setOverrides({{5, 5}}, 0)));
	expect(Outcome::Refused, u.outcome(u.client.setOverrides({{12, 1}})));
	expect(Outcome::Refused, u.outcome(u.client.writeSetting(45, 1)));
	expect(Outcome::Refused, u.outcome(u.client.writeSetting(5, 3001)));
	u.client.allowOverridesAndSettings(false);
	u.sent.clear();
	expect(Outcome::Refused, u.outcome(u.client.setOverrides({{5, 5}})));
	expect(Outcome::Refused, u.outcome(u.client.releaseOverrides()));
	expect(Outcome::Refused, u.outcome(u.client.writeSetting(5, 21)));
	u.run(330);
	for (const Frame &f : u.sent)
		TEST_ASSERT_FALSE_MESSAGE(f.is(cls::kOverride, Type::Change) || f.is(cls::kSetting, Type::Change), hex(f).c_str());
	expect(Outcome::Done, u.outcome(u.client.setMode(node::kLiving, ModeCode::High))); // needs no permission
}

static void test_mode_of_the_fan_is_not_sent_back() {
	Unit u;
	u.start();
	u.run(5);
	for (const uint16_t word : {0x0002, 0x0502}) {
		u.registers[{node::kLiving, reg::kMode}] = word;
		u.later(tunnel(kDisplay, kFan, {node::kLiving, 0x10, 0xA0, 0x2E, 0, 1, 2, static_cast<uint8_t>(word >> 8), static_cast<uint8_t>(word)}));
		u.sent.clear();
		u.run(330);
		TEST_ASSERT_TRUE(u.client.state().zone(node::kLiving).mode() == ModeCode::Medium);
		const Register mode[] = {{reg::kMode, word}};
		TEST_ASSERT_EQUAL(0, u.countSent(reportRegisters(node::kLiving, mode)));
	}
}

static void test_remote_after_a_mode_of_the_add_on() {
	Unit u;
	u.start();
	expect(Outcome::Done, u.outcome(u.client.setMode(node::kLiving, ModeCode::High)));
	u.remote(node::kSleeping, reg::kMode, 0x7318);
	u.run(1);
	TEST_ASSERT_TRUE(u.client.state().zone(node::kSleeping).mode() == ModeCode::Auto);
	TEST_ASSERT_TRUE(u.client.state().zone(node::kSleeping).source == Source::Remote);
}

static void test_first_report_of_a_sensor_keeps_the_demand() {
	Unit u;
	u.start();
	expect(Outcome::Sent, u.outcome(u.client.setDemand(node::kLiving, 45)));
	const Register mine[] = {{reg::kDemand, 45}}, none[] = {{reg::kDemand, 0}}, twenty[] = {{reg::kDemand, 20}};
	u.sent.clear();
	u.later(reportRegisters(node::kLiving, none));
	u.run(5);
	TEST_ASSERT_EQUAL(1, u.countSent(reportRegisters(node::kLiving, mine)));
	TEST_ASSERT_EQUAL(45, u.client.state().zone(node::kLiving).demand.value());
	u.later(reportRegisters(node::kLiving, twenty)); // now the sensor does want something
	u.run(1);
	u.later(reportRegisters(node::kLiving, none));
	u.run(5);
	TEST_ASSERT_EQUAL(1, u.countSent(reportRegisters(node::kLiving, mine)));
	TEST_ASSERT_FALSE(u.client.ownDemand(node::kLiving).has_value());
}

static void test_source_of_a_change() {
	Unit u;
	u.start();
	const Zone &living = u.client.state().zone(node::kLiving);
	expect(Outcome::Done, u.outcome(u.client.setMode(node::kLiving, ModeCode::High, Via::Mqtt)));
	TEST_ASSERT_TRUE(living.source == Source::AddOn && living.via == Via::Mqtt);
	u.outcome(u.client.setDemand(node::kLiving, 45, Via::Web));
	TEST_ASSERT_TRUE(living.source == Source::AddOn && living.via == Via::Web);
	// The same demand or mode again isn't a change.
	u.outcome(u.client.setDemand(node::kLiving, 45, Via::Mqtt));
	TEST_ASSERT_TRUE(living.via == Via::Web);
	expect(Outcome::Done, u.outcome(u.client.setMode(node::kLiving, ModeCode::High, Via::Mqtt)));
	TEST_ASSERT_TRUE(living.via == Via::Web);
	u.outcome(u.client.setDemand(node::kLiving, 46, Via::Mqtt));
	TEST_ASSERT_TRUE(living.via == Via::Mqtt);
	u.remote(node::kLiving, reg::kMode, 0x0918);
	u.run(1);
	TEST_ASSERT_TRUE(living.source == Source::Remote && living.via == Via::None);
	u.outcome(u.client.setDemand(node::kLiving, 46, Via::Mqtt));
	TEST_ASSERT_TRUE(living.source == Source::Remote && living.via == Via::None);
	// The other zone follows into auto-night, and that comes from the same command.
	u.outcome(u.client.setMode(node::kLiving, ModeCode::AutoNight, Via::Web));
	u.later(tunnel(kDisplay, kFan, {node::kSleeping, 0x10, 0xA0, 0x2E, 0, 1, 2, 0x02, 0x19}));
	u.registers[{node::kSleeping, reg::kMode}] = 0x0219;
	u.run(1);
	TEST_ASSERT_TRUE(u.client.state().zone(node::kSleeping).source == Source::AddOn);
	TEST_ASSERT_TRUE(u.client.state().zone(node::kSleeping).via == Via::Web);
}

static void test_time_left_of_the_overrides() {
	State s;
	TEST_ASSERT_FALSE(s.holdLeft(0).has_value());
	s.holdTime = 600;
	s.holdReadAt = 10 * kSecond;
	TEST_ASSERT_FALSE(s.holdLeft(10 * kSecond).has_value()); // the hold time stays when nothing is on
	s.overrides[kHoldItem].on = true;
	TEST_ASSERT_EQUAL(600, s.holdLeft(5 * kSecond).value());
	TEST_ASSERT_EQUAL(570, s.holdLeft(40 * kSecond).value());
	TEST_ASSERT_EQUAL(0, s.holdLeft(700 * kSecond).value());
}

static void test_settings_are_read_again() {
	Unit u;
	u.start();
	u.run(20);
	u.settings[5] = 190;
	u.sent.clear();
	const uint32_t id = u.client.readSettings();
	expect(Outcome::Refused, u.outcome(u.client.readSettings(), 0.2)); // it is already busy
	expect(Outcome::Done, u.outcome(u.client.setMode(node::kLiving, ModeCode::High))); // other commands go in between
	expect(Outcome::Done, u.outcome(id));
	TEST_ASSERT_EQUAL_DOUBLE(190, u.client.state().settings[5].value);
	for (const SettingInfo &info : settingList())
		TEST_ASSERT_EQUAL(1, u.countSent(jobs::settingQuery(info.index)));
	u.dropReplies = 4; // all tries of one message
	expect(Outcome::NotConfirmed, u.outcome(u.client.readSettings()));
}

static void test_registers_are_read() {
	Unit u;
	u.start();
	u.run(5);
	const uint32_t id = u.client.readRegisters();
	expect(Outcome::Done, u.outcome(id, 180));
	const auto &blocks = u.client.registers();
	const auto zone = std::ranges::find_if(blocks, [](const RegisterBlock &b) { return b.node == node::kLiving && b.first == reg::kDemand; });
	TEST_ASSERT_TRUE(zone != blocks.end());
	TEST_ASSERT_EQUAL(14, zone->values.size());
	TEST_ASSERT_EQUAL_HEX16(0x0118, zone->values[reg::kMode - reg::kDemand]);
	const size_t count = blocks.size();
	expect(Outcome::Done, u.outcome(u.client.readRegisters(), 180)); // replaces the old ones
	TEST_ASSERT_EQUAL(count, u.client.registers().size());
	// Pairing ends it, because a message to the bridge could cost the fan an answer.
	const uint32_t next = u.client.readRegisters();
	u.run(2);
	u.later(*Frame::parse(fromUnit(kFan, kDisplay, cls::kPairing, {0, 0xFE, 0, 0, 0, 0, 0, 0, 0}).bytes()));
	expect(Outcome::NotConfirmed, u.outcome(next, 1));
	expect(Outcome::Refused, u.outcome(u.client.readRegisters(), 0.2));
}

// The later one has a lower node, before the client has read the list of the bridge.
static void test_a_remote_is_in_the_list_once() {
	Unit u;
	u.start();
	u.registers[{node::kBridge, reg::kNodeCount}] = 2;
	u.registers[{node::kBridge, reg::kNodeCount + 1}] = 5;
	u.registers[{node::kBridge, reg::kNodeCount + 2}] = 7;
	u.remote(7, reg::kDemand, 20);
	u.run(1);
	u.remote(5, reg::kDemand, 40);
	u.run(1);
	const auto &remotes = u.client.state().remotes;
	for (int i = 0; i < 2; i++) {
		TEST_ASSERT_EQUAL(2, remotes.size());
		TEST_ASSERT_EQUAL(5, remotes[0].node);
		TEST_ASSERT_EQUAL(40, remotes[0].demand.value_or(0));
		TEST_ASSERT_EQUAL(7, remotes[1].node);
		TEST_ASSERT_EQUAL(20, remotes[1].demand.value_or(0));
		u.run(400); // the client reads the list every 5 minutes
	}
}

static void test_unit_without_duo_zone() {
	Unit u;
	u.duoZone = false;
	for (int i = 0; i < 600 && !u.client.state().zone(node::kHouse).modeWord; i++)
		u.run(0.1);
	TEST_ASSERT_TRUE(u.client.state().house && !u.client.state().duoZone);
	expect(Outcome::Done, u.outcome(u.client.setMode(node::kHouse, ModeCode::Medium)));
	expect(Outcome::Done, u.outcome(u.client.setMode(node::kHouse, ModeCode::Auto)));
	expect(Outcome::Sent, u.outcome(u.client.setDemand(node::kHouse, 45)));
	expect(Outcome::Refused, u.outcome(u.client.setDemand(node::kLiving, 45)));
	TEST_ASSERT_EQUAL_STRING(text(Reason::NoZone), text(u.results.back().reason));
	TEST_ASSERT_EQUAL(0, u.harmful);
	for (const Frame &f : u.sent)
		if (const auto rtu = Rtu::parse(f))
			TEST_ASSERT_TRUE(rtu->node == node::kHouse || rtu->node == node::kBridge);
}

// Versions before 10 lack setting 30, so all later ones have another index there.
static void test_other_fan_firmware() {
	Unit u;
	u.version = 9;
	for (int i = 0; i < 600 && !(u.client.state().settings[5].known && u.client.state().zones[2].modeWord); i++)
		u.run(0.1);
	u.run(30);
	TEST_ASSERT_TRUE(u.client.state().settings[13].known);
	TEST_ASSERT_FALSE(u.client.state().settings[53].known);
	expect(Outcome::Done, u.outcome(u.client.setMode(node::kLiving, ModeCode::High)));
	expect(Outcome::Done, u.outcome(u.client.writeSetting(5, 210)));
	expect(Outcome::Refused, u.outcome(u.client.writeSetting(34, 2)));
	TEST_ASSERT_EQUAL_STRING(text(Reason::OtherVersion), text(u.results.back().reason));
	for (const Frame &f : u.sent)
		TEST_ASSERT_FALSE(f.messageClass() == cls::kSetting && f.data()[17] >= kFirstVersionedSetting);
}

// The fan answers for five seconds before the client can notice its start.
static void test_no_valve_override_while_the_fan_starts() {
	const Frame write = jobs::overrideWrite(18, 200, true);
	for (double at = -2; at < 9; at += 0.1) {
		Unit u;
		u.start();
		u.run(91);
		uint32_t id = 0;
		if (at < 0) {
			id = u.client.setOverrides({{5, 5}, {18, 100}});
			u.run(-at);
		}
		u.restartFan();
		if (at >= 0) {
			u.runStart(at);
			id = u.client.setOverrides({{5, 5}, {18, 100}});
		}
		u.sent.clear();
		u.runStart(20);
		TEST_ASSERT_EQUAL(0, u.countSent(write));
		TEST_ASSERT_FALSE(u.overrides[18].second);
		TEST_ASSERT_FALSE(u.overrides[5].second); // nothing stays on without a countdown
		if (at > -1.5) // else it was done before
			TEST_ASSERT_TRUE(std::ranges::any_of(u.results, [&](const Result &r) { return r.id == id && r.reason == Reason::Calibrating; }));
	}
	Unit u;
	u.start();
	u.run(91);
	u.restartFan();
	u.runStart(3);
	expect(Outcome::Done, u.outcome(u.client.setOverrides({{5, 5}}), 3)); // a temperature does no harm
}

static void test_valve_override_waits_for_a_quiet_fan() {
	Unit u;
	u.start();
	u.run(91);
	u.fanAsks = false; // longer than normal, but not a restart
	u.run(2);
	const uint32_t id = u.client.setOverrides({{18, 100}});
	u.run(1);
	TEST_ASSERT_EQUAL(0, u.countSent(jobs::overrideWrite(18, 200, true)));
	u.fanAsks = true;
	expect(Outcome::Done, u.outcome(id, 5));
	TEST_ASSERT_EQUAL(1, u.count);
}

static void test_nothing_counts_as_sent_on_a_stuck_bus() {
	const Register living[] = {{reg::kDemand, 45}}, none[] = {{reg::kDemand, 0}}, high[] = {{reg::kMode, 0x0203}};
	Unit u;
	u.start();
	u.run(5);
	u.busStuck = true;
	expect(Outcome::NotConfirmed, u.outcome(u.client.setDemand(node::kLiving, 45)));
	TEST_ASSERT_EQUAL_STRING(text(Reason::NoReply), text(u.results.back().reason));
	TEST_ASSERT_FALSE(u.client.ownDemand(node::kLiving).has_value());
	TEST_ASSERT_EQUAL(0, u.client.state().zone(node::kLiving).demand.value_or(0));
	u.busStuck = false;
	u.run(5);

	// The bridge has the mode, and then the bus gets stuck. The fan gets the mode later.
	const uint32_t id = u.client.setMode(node::kLiving, ModeCode::High);
	while (u.registers[{node::kLiving, reg::kMode}] != 0x0203)
		u.run(0.001);
	u.busStuck = true;
	expect(Outcome::NotConfirmed, u.outcome(id, 300));
	TEST_ASSERT_EQUAL(0, u.countSent(reportRegisters(node::kLiving, high)));
	u.busStuck = false;
	u.run(65);
	TEST_ASSERT_GREATER_THAN(0, u.countSent(reportRegisters(node::kLiving, high)));

	// The end of a demand, and a demand that the fan has lost, are tried again.
	u.client.setDemandLimit(60 * kSecond);
	expect(Outcome::Sent, u.outcome(u.client.setDemand(node::kLiving, 45)));
	u.run(50);
	u.busStuck = true;
	u.run(30);
	TEST_ASSERT_EQUAL(45, u.client.ownDemand(node::kLiving).value_or(0));
	u.busStuck = false;
	u.run(40);
	TEST_ASSERT_FALSE(u.client.ownDemand(node::kLiving).has_value());
	TEST_ASSERT_EQUAL(2, u.countSent(reportRegisters(node::kLiving, none)));

	u.client.setDemandLimit(0);
	expect(Outcome::Sent, u.outcome(u.client.setDemand(node::kLiving, 45)));
	u.fanRuns = false;
	u.run(10);
	u.fanRuns = true;
	u.run(30);
	u.sent.clear();
	u.busStuck = true;
	u.run(20);
	u.busStuck = false;
	u.run(30);
	TEST_ASSERT_EQUAL(1, u.countSent(reportRegisters(node::kLiving, living)));
}

static void test_house_timer_on_a_stuck_bus() {
	Unit u;
	u.start();
	u.run(5);
	const uint32_t id = u.client.setTimer(node::kHouse, 20);
	while (static_cast<uint8_t>(u.registers[{node::kHouse, reg::kMode}]) != 0x0D)
		u.run(0.001);
	u.busStuck = true;
	expect(Outcome::NotConfirmed, u.outcome(id, 300));
	TEST_ASSERT_EQUAL(0, u.client.state().zone(node::kHouse).timer); // the fan counts down, and it knows nothing
}

static void test_no_demand_during_zone_set_up() {
	const Register living[] = {{reg::kDemand, 45}}, none[] = {{reg::kDemand, 0}};
	Unit u;
	u.start();
	u.client.setDemandLimit(30 * kSecond);
	expect(Outcome::Sent, u.outcome(u.client.setDemand(node::kLiving, 45)));
	u.setUpZones(true);
	u.sent.clear();
	u.run(60);
	TEST_ASSERT_EQUAL(0, u.countSent(reportRegisters(node::kLiving, none)));
	u.setUpZones(false);
	u.run(10);
	TEST_ASSERT_EQUAL(2, u.countSent(reportRegisters(node::kLiving, none)));
	TEST_ASSERT_EQUAL(0, u.client.state().zone(node::kLiving).demand.value_or(1));

	// A demand that was already waiting, and the second message of one.
	const uint32_t first = u.client.setDemand(node::kLiving, 45);
	const uint32_t second = u.client.setDemand(node::kLiving, 45);
	u.sent.clear();
	while (!u.countSent(reportRegisters(node::kLiving, living)))
		u.run(0.001);
	u.setUpZones(true);
	expect(Outcome::Sent, u.outcome(first));
	expect(Outcome::Refused, u.outcome(second));
	TEST_ASSERT_EQUAL_STRING(text(Reason::Setup), text(u.results.back().reason));
	TEST_ASSERT_EQUAL(1, u.countSent(reportRegisters(node::kLiving, living)));
}

static void test_demand_limit_while_paused() {
	Unit u;
	u.start();
	u.run(5);
	const Register none[] = {{reg::kDemand, 0}};
	u.client.setDemandLimit(30 * kSecond);
	expect(Outcome::Sent, u.outcome(u.client.setDemand(node::kLiving, 45)));
	u.client.pause(true);
	u.run(20 * 60);
	TEST_ASSERT_EQUAL(45, u.client.ownDemand(node::kLiving).value_or(0));
	TEST_ASSERT_EQUAL(0, u.countSent(reportRegisters(node::kLiving, none)));

	// The end of the demand didn't fill the queue, and it comes after the pause.
	const uint32_t id = u.client.setMode(node::kLiving, ModeCode::High);
	u.client.pause(false);
	expect(Outcome::Done, u.outcome(id));
	u.run(10);
	TEST_ASSERT_FALSE(u.client.ownDemand(node::kLiving).has_value());
	TEST_ASSERT_EQUAL(2, u.countSent(reportRegisters(node::kLiving, none)));
}

static void test_timer_of_a_remote() {
	for (const bool minutesFirst : {false, true}) {
		Unit u;
		u.start();
		u.run(2);
		const Zone &house = u.client.state().zone(node::kHouse);
		u.startTimer(node::kLiving, 7, 20, minutesFirst);
		u.run(10);
		TEST_ASSERT_EQUAL(0, house.timer);
		u.startTimer(node::kHouse, 5, 10, minutesFirst);
		TEST_ASSERT_EQUAL(10, house.timer);
		u.run(125);
		TEST_ASSERT_EQUAL(8, house.timer);
		u.startTimer(node::kSleeping, 6, 30, minutesFirst); // while the timer of the house runs
		TEST_ASSERT_EQUAL(8, house.timer);
		u.run(10);
		u.startTimer(node::kHouse, 5, 30, minutesFirst); // the same button again
		TEST_ASSERT_EQUAL(30, house.timer);
	}
}

static void test_a_new_device_on_the_node_of_an_old_one() {
	Unit u;
	const auto device = [&](uint16_t id, const char *name, uint16_t type) {
		for (uint16_t i = 0; i < 16; i++)
			u.registers[{6, reg::kIdentity + i}] = 0;
		u.registers[{6, reg::kIdentity + 1}] = id;
		for (int i = 0; i < 4; i++)
			u.registers[{6, reg::kIdentity + 11 + i}] = static_cast<uint16_t>(name[2 * i] << 8 | name[2 * i + 1]);
		u.registers[{6, reg::kDeviceType}] = type;
	};
	u.registers[{node::kBridge, reg::kNodeCount}] = 1;
	u.registers[{node::kBridge, reg::kNodeCount + 1}] = 6;
	device(0x1111, "OLDNAME1", 0x22);
	u.start();
	u.run(30);
	const auto &remotes = u.client.state().remotes;
	TEST_ASSERT_EQUAL(1, remotes.size());
	TEST_ASSERT_EQUAL_STRING("OLDNAME1", remotes[0].name.c_str());
	for (int i = 0; i < 5; i++) {
		u.later(fromUnit(kFan, kDisplay, cls::kPairing, {0, 0xFE, 0, 0, 0, 0, 0, 0, 0}));
		u.run(1);
	}
	device(0x2222, "NEWNAME2", 0x28);
	u.run(20);
	TEST_ASSERT_EQUAL(1, remotes.size());
	TEST_ASSERT_EQUAL_STRING("NEWNAME2", remotes[0].name.c_str());
	TEST_ASSERT_EQUAL_HEX32(0x2222, remotes[0].rfId);
	TEST_ASSERT_EQUAL_HEX32(0x28, remotes[0].type.value_or(0));
}

int main() {
	UNITY_BEGIN();
	RUN_TEST(test_mode_goes_to_bridge_and_fan);
	RUN_TEST(test_mode_that_the_fan_refuses);
	RUN_TEST(test_unconfirmed_mode_is_repeated_until_a_remote_changes_it);
	RUN_TEST(test_demand_ends_after_the_limit_or_with_a_sensor);
	RUN_TEST(test_fan_restart);
	RUN_TEST(test_no_valve_override_while_the_fan_starts);
	RUN_TEST(test_valve_override_waits_for_a_quiet_fan);
	RUN_TEST(test_nothing_counts_as_sent_on_a_stuck_bus);
	RUN_TEST(test_house_timer_on_a_stuck_bus);
	RUN_TEST(test_no_demand_during_zone_set_up);
	RUN_TEST(test_demand_limit_while_paused);
	RUN_TEST(test_timer_of_a_remote);
	RUN_TEST(test_a_new_device_on_the_node_of_an_old_one);
	RUN_TEST(test_waits_for_the_fan_after_a_power_cut);
	RUN_TEST(test_override_count_stays_right);
	RUN_TEST(test_end_of_overrides_is_read_at_once);
	RUN_TEST(test_override_without_countdown_is_released);
	RUN_TEST(test_lost_replies);
	RUN_TEST(test_mode_of_the_fan_is_not_sent_back);
	RUN_TEST(test_remote_after_a_mode_of_the_add_on);
	RUN_TEST(test_first_report_of_a_sensor_keeps_the_demand);
	RUN_TEST(test_a_change_on_the_display_is_read);
	RUN_TEST(test_polls_without_a_reply_come_back);
	RUN_TEST(test_silent_bridge_does_not_stop_the_rest);
	RUN_TEST(test_refusals);
	RUN_TEST(test_source_of_a_change);
	RUN_TEST(test_time_left_of_the_overrides);
	RUN_TEST(test_settings_are_read_again);
	RUN_TEST(test_registers_are_read);
	RUN_TEST(test_a_remote_is_in_the_list_once);
	RUN_TEST(test_unit_without_duo_zone);
	RUN_TEST(test_other_fan_firmware);
	return UNITY_END();
}
