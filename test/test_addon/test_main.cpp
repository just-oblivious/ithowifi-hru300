// SPDX-License-Identifier: GPL-3.0-or-later
#include <app_image.h>
#include <commands.h>
#include <discovery.h>
#include <dns_answer.h>
#include <i2c_decoder.h>
#include <json.h>
#include <message_buffer.h>
#include <ip_address.h>
#include <mqtt_settings.h>
#include <origin.h>
#include <record.h>
#include <cmath>
#include <set>
#include <unity.h>
#include <utility>

#include "../hex.h"

void setUp() {}
void tearDown() {}

namespace {

// Draws the two lines as a bus does and samples them a few times per phase.
struct Lines {
	uint8_t buffer[8] = {};
	I2cDecoder decoder;
	int stops = 0, starts = 0;

	Lines() { decoder.begin(buffer, sizeof buffer); }
	void set(bool sda, bool scl, int samples = 3) {
		for (int i = 0; i < samples; i++) {
			const auto event = decoder.sample(sda, scl);
			stops += event == I2cDecoder::Event::Stop;
			starts += event == I2cDecoder::Event::Start;
		}
	}
	void bit(bool value) {
		set(value, false);
		set(value, true);
	}
	void byte(uint8_t value, bool ack = true) {
		for (int i = 7; i >= 0; i--)
			bit(value >> i & 1);
		bit(!ack);
	}
	void stop() {
		set(false, false);
		set(false, true);
		set(true, true);
	}
};

} // namespace

static void test_a_message() {
	Lines l;
	for (uint8_t b : {0x82, 0x80, 0xFF, 0x00})
		l.byte(b);
	l.stop();
	TEST_ASSERT_EQUAL(1, l.stops);
	TEST_ASSERT_TRUE(l.decoder.isWhole());
	TEST_ASSERT_EQUAL(4, l.decoder.size());
	TEST_ASSERT_EQUAL_STRING("82 80 FF 00", hex(hru::Bytes(l.buffer, 4)).c_str());
	TEST_ASSERT_EQUAL(0, l.decoder.nacks());
}

static void test_lines_that_change_between_two_samples() {
	Lines l;
	// The clock falls and the data changes at the same time: not a stop or a start.
	l.set(false, true, 1);
	for (int i = 0; i < 8; i++) {
		l.set(i % 2, false, 1);
		l.set(i % 2, true, 1);
	}
	l.set(false, false, 1);
	l.set(false, true, 1);
	TEST_ASSERT_EQUAL(0, l.stops + l.starts);
	TEST_ASSERT_EQUAL(1, l.decoder.size());
	TEST_ASSERT_EQUAL_HEX8(0x55, l.buffer[0]);
}

static void test_no_acknowledge_and_a_second_start() {
	Lines l;
	l.byte(0x82, false);
	l.set(true, false);
	l.set(true, true);
	l.set(false, true);
	TEST_ASSERT_EQUAL(1, l.starts);
	TEST_ASSERT_TRUE(l.decoder.isWhole());
	TEST_ASSERT_EQUAL(1, l.decoder.nacks());
}

static void test_a_broken_or_long_message() {
	Lines broken;
	broken.byte(0x82);
	broken.bit(1);
	broken.bit(0);
	broken.stop();
	TEST_ASSERT_FALSE(broken.decoder.isWhole());

	Lines tooLong;
	for (int i = 0; i < 9; i++)
		tooLong.byte(1);
	tooLong.stop();
	TEST_ASSERT_FALSE(tooLong.decoder.isWhole());
	TEST_ASSERT_EQUAL(9, tooLong.decoder.size());
}

static void test_first_messages() {
	uint8_t memory[20];
	MessageBuffer buffer(memory, sizeof memory);
	size_t position = 0;
	MessageBuffer::Message m;
	TEST_ASSERT_FALSE(buffer.next(position, m));
	const uint8_t bytes[] = {0x82, 0x80, 0xCF};
	TEST_ASSERT_TRUE(buffer.add(70000, true, bytes));
	TEST_ASSERT_FALSE(buffer.isFull());
	TEST_ASSERT_TRUE(buffer.add(70005, false, {}));
	TEST_ASSERT_FALSE(buffer.add(70010, true, bytes)); // 5 bytes are left
	TEST_ASSERT_TRUE(buffer.isFull());
	TEST_ASSERT_FALSE(buffer.add(70011, true, {})); // no gaps

	TEST_ASSERT_TRUE(buffer.next(position, m));
	TEST_ASSERT_EQUAL(70000, m.milliseconds);
	TEST_ASSERT_TRUE(m.valid);
	TEST_ASSERT_EQUAL_STRING("82 80 CF", hex(m.bytes).c_str());
	TEST_ASSERT_TRUE(buffer.next(position, m));
	TEST_ASSERT_EQUAL(70005, m.milliseconds);
	TEST_ASSERT_FALSE(m.valid);
	TEST_ASSERT_EQUAL(0, m.bytes.size());
	TEST_ASSERT_FALSE(buffer.next(position, m));
}

static void test_origin() {
	const auto same = [](std::string_view host, std::string_view origin) { return isSameOrigin(host, origin, "hru300", "lan example.com"); };
	TEST_ASSERT_TRUE(same("192.168.1.5", ""));
	TEST_ASSERT_TRUE(same("192.168.1.5", "http://192.168.1.5"));
	TEST_ASSERT_TRUE(same("192.168.1.5:8080", "http://192.168.1.5:8080"));
	TEST_ASSERT_TRUE(same("[fe80::1]", "http://[fe80::1]"));
	TEST_ASSERT_TRUE(same("HRU300.lan", "http://hru300.lan"));
	TEST_ASSERT_FALSE(same("192.168.1.5", "http://example.com"));
	TEST_ASSERT_FALSE(same("192.168.1.5", "http://hru300.example.com")); // an allowed domain is no reason to trust its website
	TEST_ASSERT_FALSE(same("192.168.1.5", "null"));
	TEST_ASSERT_FALSE(same("192.168.1.5", "http://192.168.1.50"));
	TEST_ASSERT_FALSE(same("example.org", "http://example.org")); // a domain that points at the add-on
	TEST_ASSERT_FALSE(same("hru300.example.org", "http://hru300.example.org"));
	TEST_ASSERT_FALSE(same("", ""));
}

static void test_own_host() {
	const auto own = [](std::string_view host, std::string_view domains = kDefaultDomains) { return isOwnHost(host, "hru300", domains); };
	for (const char *host : {"192.168.1.5", "192.168.1.5:8080", "[fe80::1]:80", "hru300", "hru300:8080", "hru300.local", "HRU300.LOCAL", "hru300.local.", "hru300.",
			 "hru300.lan", "hru300.home", "hru300.home.arpa", "hru300.internal", "hru300.localdomain:80"})
		TEST_ASSERT_TRUE_MESSAGE(own(host), host);
	for (const char *host : {"", ".", ":80", "other", "other.local", "local", "hru300.example.com", "hru300.lan.example.com", "hru300.local.example.com",
			 "hru300.evil.lan", "xhru300.lan", "hru300xlan", "hru300.arpa", "hru300.fritz.box", "192.168.1.5.example.com"})
		TEST_ASSERT_FALSE_MESSAGE(own(host), host);
	// Without domains, the address and the .local name still work, so nobody can lock themselves out.
	TEST_ASSERT_TRUE(own("192.168.1.5", ""));
	TEST_ASSERT_TRUE(own("hru300", ""));
	TEST_ASSERT_TRUE(own("hru300.local", ""));
	TEST_ASSERT_FALSE(own("hru300.lan", ""));
	TEST_ASSERT_TRUE(own("hru300.example.com", "lan example.com"));
	TEST_ASSERT_TRUE(own("Fan.Example.com:80", "fan.example.com"));
	TEST_ASSERT_FALSE(own("other.example.com", "lan example.com"));
	TEST_ASSERT_FALSE(own("example.com.evil.org", "example.com"));
}

static void test_domains() {
	const auto text = [](std::string_view domains) { return parseDomains(domains).value_or("invalid"); };
	TEST_ASSERT_EQUAL_STRING(std::string(kDefaultDomains).c_str(), text(kDefaultDomains).c_str());
	TEST_ASSERT_EQUAL_STRING("", text("").c_str());
	TEST_ASSERT_EQUAL_STRING("", text(" , ").c_str());
	TEST_ASSERT_EQUAL_STRING("lan example.com xn--bcher-kva.example", text("  .lan, Example.COM,xn--bcher-kva.example\n").c_str());
	for (const char *domain : {"http://example.com", "example.com/", "example.com:80", "example..com", "example.com.", ".", "..lan", "-a.com", "a-.com", "*.example.com",
			 "a_b.com", "b\xC3\xBC" "cher.example", "lan;home"})
		TEST_ASSERT_EQUAL_STRING_MESSAGE("invalid", text(domain).c_str(), domain);
	TEST_ASSERT_TRUE(parseDomains(std::string(63, 'a')).has_value());
	TEST_ASSERT_FALSE(parseDomains(std::string(64, 'a')).has_value());
	std::string list = std::string(63, 'a') + " " + std::string(63, 'b') + " " + std::string(63, 'c') + " 12345678"; // 200
	TEST_ASSERT_TRUE(parseDomains(list).has_value());
	TEST_ASSERT_FALSE(parseDomains(list + "9").has_value());
}

static void test_json() {
	hru::State s;
	TEST_ASSERT_EQUAL_STRING("{\"duo_zone\":false,\"setup\":false,\"bridge_answers\":true,\"live_valves\":null}", hru::json::device(s).c_str());
	TEST_ASSERT_EQUAL_STRING("{}", hru::json::status(s).c_str());
	TEST_ASSERT_EQUAL_STRING("[]", hru::json::remotes(s).c_str());
	s.zone(hru::node::kLiving).modeWord = 0x0318;
	s.zone(hru::node::kLiving).co2 = 612;
	TEST_ASSERT_EQUAL_STRING("{\"mode\":\"auto\",\"demand\":null,\"timer\":0,\"co2\":612,\"valve_open\":null,\"source\":null,\"via\":null,\"confirmed\":false}",
		hru::json::zone(s, hru::node::kLiving).c_str());
	s.zone(hru::node::kLiving).source = hru::Source::AddOn;
	s.zone(hru::node::kLiving).via = hru::Via::Mqtt;
	TEST_ASSERT_TRUE(hru::json::zone(s, hru::node::kLiving).find("\"source\":\"addon\",\"via\":\"mqtt\"") != std::string::npos);
	TEST_ASSERT_EQUAL_STRING("{\"node\":3,\"first\":41000,\"count\":2,\"values\":[0,65535]}", hru::json::registers({3, 41000, 2, {0, 0xFFFF}}).c_str());
	TEST_ASSERT_EQUAL_STRING("{\"node\":6,\"first\":41300,\"count\":1,\"exception\":5}", hru::json::registers({6, 41300, 1, {}, 5}).c_str());
	TEST_ASSERT_EQUAL_STRING("{\"node\":6,\"first\":41300,\"count\":1,\"exception\":null}", hru::json::registers({6, 41300, 1}).c_str());
	s.settings[5] = {true, hru::Datatype{0x91}, 20.5, 15, 25, 0.5};
	TEST_ASSERT_EQUAL_STRING("{\"desired_temperature\":{\"value\":20.5,\"min\":15,\"max\":25,\"step\":0.5,\"writable\":true}}",
		hru::json::settings(s).c_str());
	s.settings[5].high = INFINITY;
	TEST_ASSERT_TRUE(hru::json::settings(s).find("\"max\":null") != std::string::npos);
	TEST_ASSERT_EQUAL_STRING("null", hru::json::number(-INFINITY).c_str());
	TEST_ASSERT_EQUAL_STRING("null", hru::json::number(NAN).c_str());
	TEST_ASSERT_EQUAL_STRING("-0.5", hru::json::number(-0.5).c_str());
	TEST_ASSERT_EQUAL_STRING("\"a\\\"\\\\\\u000a\"", hru::json::quoted("a\"\\\n").c_str());
}

// A browser closes a websocket that gets a text with invalid UTF-8.
static void test_json_is_valid_utf8() {
	const auto expect = [](const char *wanted, const char *text) {
		TEST_ASSERT_EQUAL_STRING((std::string("\"") + wanted + "\"").c_str(), hru::json::quoted(text).c_str());
	};
	const std::string bad = "\xEF\xBF\xBD"; // U+FFFD
	expect("20 \xC2\xB0" "C, CO\xE2\x82\x82, \xF0\x9F\x8C\x80", "20 \xC2\xB0" "C, CO\xE2\x82\x82, \xF0\x9F\x8C\x80");
	expect("\xED\x9F\xBF\xEE\x80\x80\xF4\x8F\xBF\xBF", "\xED\x9F\xBF\xEE\x80\x80\xF4\x8F\xBF\xBF"); // next to what is invalid
	expect(("20 " + bad).c_str(), "20 \xC2");                      // cut off
	expect(("CO" + bad + bad).c_str(), "CO\xE2\x82");
	expect((bad + "a" + bad + "b").c_str(), "\x80" "a\xFF" "b");
	expect((bad + "\\\"").c_str(), "\xC2\"");                     // the quote still gets its backslash
	expect((bad + bad).c_str(), "\xC0\xAF");                       // longer than needed
	expect((bad + bad + bad).c_str(), "\xE0\x80\xAF");
	expect((bad + bad + bad).c_str(), "\xED\xA0\x80");             // half of a pair of UTF-16
	expect((bad + bad + bad + bad).c_str(), "\xF4\x90\x80\x80"); // above U+10FFFF
}

static void test_mqtt_settings() {
	const auto isFine = [](auto change) {
		MqttSettings s;
		s.host = "broker.home";
		change(s);
		return findProblem(s).empty();
	};
	TEST_ASSERT_TRUE(isFine([](MqttSettings &) {}));
	TEST_ASSERT_TRUE(isFine([](MqttSettings &s) { s.host = "fd00::5"; }));
	TEST_ASSERT_TRUE(isFine([](MqttSettings &s) { s.host = ""; }));
	TEST_ASSERT_TRUE(isFine([](MqttSettings &s) { s.base = "house/fan"; }));
	TEST_ASSERT_TRUE(isFine([](MqttSettings &s) { s.discoveryPrefix = ""; }));
	TEST_ASSERT_FALSE(isFine([](MqttSettings &s) { s.host = "mqtt://broker"; }));
	TEST_ASSERT_FALSE(isFine([](MqttSettings &s) { s.port = 0; }));
	TEST_ASSERT_FALSE(isFine([](MqttSettings &s) { s.password = "secret"; })); // without a username
	for (const char *topic : {"", "/a", "a/", "a//b", "a/+/b", "#", "$SYS/a", "a\nb"})
		TEST_ASSERT_FALSE_MESSAGE(isFine([&](MqttSettings &s) { s.base = topic; }), topic);
}

static void test_ip_address() {
	TEST_ASSERT_TRUE((parseIpAddress("192.168.1.50") == std::array<uint8_t, 4>{192, 168, 1, 50}));
	TEST_ASSERT_TRUE((parseIpAddress("0.0.0.0") == std::array<uint8_t, 4>{}));
	TEST_ASSERT_TRUE((parseIpAddress("255.255.255.0") == std::array<uint8_t, 4>{255, 255, 255, 0}));
	for (const char *text : {"", "1", "192.168.1", "192.168.1.", ".192.168.1", "192.168.1.50.", "192.168.1.50.1", "192.168..50", "192.168.001.050", "192.168.1.00",
			 "192.168.1.256", "192.168.1.1000", "192.168.1.-1", "192.168.1.+1", "192.168.1.0x10", "192.168.1.50 ", " 192.168.1.50", "192,168,1,50", "router"})
		TEST_ASSERT_FALSE_MESSAGE(parseIpAddress(text).has_value(), text);
	TEST_ASSERT_TRUE((parseIpAddress(std::string_view("10.0.0.123").substr(0, 8)) == std::array<uint8_t, 4>{10, 0, 0, 1})); // not beyond the end
}

static void test_record() {
	const Record record = {{"ssid", "a=b\nport=1\\n\\\xff"}, {"password", ""}, {"port", "1883"}};
	const std::string text = packRecord(record);
	TEST_ASSERT_TRUE(unpackRecord(text) == record);
	TEST_ASSERT_TRUE(unpackRecord("").empty());
	TEST_ASSERT_EQUAL(2, unpackRecord(std::string_view(text).substr(0, text.size() - 1)).size()); // the last one isn't complete
	TEST_ASSERT_TRUE(unpackRecord("no\nx=1\ny=2\\\n") == (Record{{"x", "1"}, {"y", "2\\"}}));
}

static std::set<std::string> findEntities(const hru::State &state, bool control = false) {
	std::set<std::string> topics, removed;
	discovery::forEach(state, {"0a0b0c", "hru300", "homeassistant", "1", "", control}, [&](const std::string &topic, const std::string &payload) {
		TEST_ASSERT_TRUE_MESSAGE((payload.empty() ? removed : topics).insert(topic).second, topic.c_str()); // every entity once
		if (payload.empty())
			return;
		TEST_ASSERT_TRUE(payload.starts_with("{\"~\":\"hru300\"") && payload.ends_with("}"));
	});
	TEST_ASSERT_TRUE(!control || removed.empty());
	return topics;
}

static void test_discovery() {
	hru::State s;
	TEST_ASSERT_EQUAL(0, findEntities(s).size());
	s.status.emplace();
	s.device = {7, 4, 11, 10}; // another unit
	TEST_ASSERT_EQUAL(0, findEntities(s).size());
	s.device = {7, 1, 11, 9}; // another fan firmware
	const auto unit = findEntities(s);
	TEST_ASSERT_TRUE(unit.contains("homeassistant/sensor/hru300_0a0b0c/fan_speed/config"));
	TEST_ASSERT_TRUE(unit.contains("homeassistant/binary_sensor/hru300_0a0b0c/filter/config"));
	TEST_ASSERT_FALSE(unit.contains("homeassistant/sensor/hru300_0a0b0c/humidity/config")); // no sensor for it
	s.house = true;
	const auto single = findEntities(s);
	TEST_ASSERT_TRUE(single.contains("homeassistant/select/hru300_0a0b0c/house_mode/config"));
	TEST_ASSERT_FALSE(single.contains("homeassistant/select/hru300_0a0b0c/living_mode/config"));
	s.duoZone = true;
	s.zone(hru::node::kLiving).co2 = 600;
	const auto zones = findEntities(s);
	TEST_ASSERT_TRUE(zones.contains("homeassistant/sensor/hru300_0a0b0c/living_co2/config"));
	TEST_ASSERT_FALSE(zones.contains("homeassistant/sensor/hru300_0a0b0c/sleeping_co2/config"));
	TEST_ASSERT_TRUE(zones.contains("homeassistant/button/hru300_0a0b0c/filter_replaced/config")); // without permission
	TEST_ASSERT_TRUE(zones.contains("homeassistant/select/hru300_0a0b0c/living_mode/config"));
	const auto controls = findEntities(s, true);
	hru::Remote remote;
	s.remotes.push_back(remote); // the bridge hasn't told its identity yet
	remote.rfId = 0x34560012;
	remote.signal = -46;
	s.remotes.push_back(remote);
	TEST_ASSERT_EQUAL(zones.size() + 1, findEntities(s).size());
	TEST_ASSERT_TRUE(findEntities(s).contains("homeassistant/sensor/hru300_0a0b0c/remote_123456_signal/config"));
}

static void test_override_entities() {
	hru::State s;
	s.device = {7, 1, 11, 10};
	s.holdTime = 0;
	const std::string speed = "homeassistant/number/hru300_0a0b0c/override_fan_speed/config";
	TEST_ASSERT_EQUAL(1, findEntities(s).size()); // the time left
	TEST_ASSERT_FALSE(findEntities(s, true).contains(speed)); // its range is a setting
	s.settings[53].known = true;
	s.settings[53].value = 2250;
	TEST_ASSERT_EQUAL(1 + hru::overrideList().size() + 1, findEntities(s, true).size()); // the release button
	TEST_ASSERT_TRUE(findEntities(s, true).contains(speed));
	TEST_ASSERT_EQUAL(1, findEntities(s).size());
}

static void test_zone_commands() {
	using Kind = commands::Field::Kind;
	using hru::ModeCode;
	namespace node = hru::node;
	commands::Zone z;
	const auto parse = [&](std::vector<commands::Field> fields, uint8_t zone) {
		z = {};
		return commands::parse(fields, zone, z).empty();
	};
	TEST_ASSERT_TRUE(parse({{"mode", Kind::Text, 0, "auto_night"}}, node::kSleeping));
	TEST_ASSERT_TRUE(z.mode == ModeCode::AutoNight && !z.changesDemand && !z.timer);
	TEST_ASSERT_TRUE(parse({{"mode", Kind::Text, 0, "auto"}, {"demand", Kind::Number, 45}}, node::kHouse));
	TEST_ASSERT_TRUE(z.mode == ModeCode::Auto && z.demand == 45);
	TEST_ASSERT_TRUE(parse({{"demand", Kind::Null}}, node::kLiving));
	TEST_ASSERT_TRUE(z.changesDemand && !z.demand);
	TEST_ASSERT_TRUE(parse({{"timer", Kind::Number, 20}}, node::kHouse));
	TEST_ASSERT_TRUE(z.timer == 20);
	for (const std::vector<commands::Field> &bad : std::vector<std::vector<commands::Field>>{
			{}, {{"mode", Kind::Text, 0, "timer"}}, {{"mode", Kind::Text, 0, "off"}}, {{"mode", Kind::Number, 3}}, {{"mode", Kind::Null}},
			{{"demand", Kind::Number, 101}}, {{"demand", Kind::Number, -1}}, {{"demand", Kind::Number, NAN}}, {{"demand", Kind::Text, 0, "45"}},
			{{"timer", Kind::Number, 15}}, {{"timer", Kind::Null}}, {{"timer", Kind::Number, 10}, {"demand", Kind::Number, 10}}, {{"speed", Kind::Number, 1}}})
		TEST_ASSERT_FALSE(parse(bad, node::kLiving));
	TEST_ASSERT_TRUE(parse({{"mode", Kind::Text, 0, "medium"}}, node::kHouse));
	TEST_ASSERT_FALSE(parse({{"mode", Kind::Text, 0, "auto_night"}}, node::kHouse));
	TEST_ASSERT_TRUE(commands::findZone("living") == node::kLiving);
	TEST_ASSERT_FALSE(commands::findZone("attic").has_value());
}

static hru::Settings exampleSettings() {
	hru::Settings s;
	s[5] = {true, {}, 21, 12, 25.5, 0.1};
	s[96] = {true, {}, 1, 0, 1, 1};
	s[45] = {true, {}, 6, 1, 16, 1};
	return s;
}

static void test_setting_commands() {
	using Kind = commands::Field::Kind;
	const hru::Settings settings = exampleSettings();
	commands::SettingWrite out;
	const auto parse = [&](std::vector<commands::Field> fields) { return commands::parse(fields, settings, out); };
	TEST_ASSERT_EQUAL_STRING("", parse({{"desired_temperature", Kind::Number, 20.3}}).c_str());
	TEST_ASSERT_EQUAL(5, out.index);
	TEST_ASSERT_EQUAL_DOUBLE(20.3, out.value);
	TEST_ASSERT_EQUAL_STRING("", parse({{"desired_temperature", Kind::Number, 25.5}}).c_str());
	TEST_ASSERT_EQUAL_STRING("desired_temperature has to be 12 to 25.5 in steps of 0.1", parse({{"desired_temperature", Kind::Number, 25.6}}).c_str());
	for (const std::vector<commands::Field> &bad : std::vector<std::vector<commands::Field>>{
			{}, {{"desired_temperature", Kind::Number, 20.35}}, {{"desired_temperature", Kind::Number, NAN}}, {{"desired_temperature", Kind::Null}},
			{{"desired_temperature", Kind::Text, 0, "21"}}, {{"desired_temperature", Kind::Number, 21}, {"night_boost", Kind::Number, 1}},
			{{"radio_setting", Kind::Number, 6}}, {{"low_speed", Kind::Number, 1000}}, {{"calibration", Kind::Number, 1}}})
		TEST_ASSERT_FALSE(parse(bad).empty());
}

static void test_setting_entities() {
	hru::State s;
	s.device = {7, 1, 11, 10};
	s.settings = exampleSettings();
	TEST_ASSERT_EQUAL(0, findEntities(s).size());
	const auto entities = findEntities(s, true);
	TEST_ASSERT_EQUAL(1, entities.size()); // the other settings are only on the page
	TEST_ASSERT_TRUE(entities.contains("homeassistant/number/hru300_0a0b0c/setting_desired_temperature/config"));
}

static void test_override_commands() {
	using Kind = commands::Field::Kind;
	const auto parse = [](std::vector<commands::Field> fields, commands::Overrides &out) {
		out = {};
		return commands::parse(fields, out);
	};
	commands::Overrides o;
	TEST_ASSERT_EQUAL_STRING("", parse({{"intake_temperature", Kind::Number, 5.5}, {"bypass_open", Kind::Number, 100}}, o).c_str());
	TEST_ASSERT_EQUAL(2, o.set.size());
	TEST_ASSERT_EQUAL(5, o.set[0].item);
	TEST_ASSERT_EQUAL_DOUBLE(5.5, o.set[0].value);
	TEST_ASSERT_EQUAL(600, o.hold);
	TEST_ASSERT_EQUAL_STRING("", parse({{"hold_time", Kind::Number, 90}, {"intake_temperature", Kind::Number, 5}}, o).c_str());
	TEST_ASSERT_EQUAL(90, o.hold);
	TEST_ASSERT_EQUAL_STRING("", parse({{"intake_temperature", Kind::Null}, {"supply_temperature", Kind::Null}}, o).c_str());
	TEST_ASSERT_EQUAL(2, o.release.size());
	for (const std::vector<commands::Field> &bad : std::vector<std::vector<commands::Field>>{
			{}, {{"hold_time", Kind::Number, 600}}, {{"cec", Kind::Number, 1}}, {{"intake_temperature", Kind::Other}}, {{"intake_temperature", Kind::Text, 0, "5"}},
			{{"intake_temperature", Kind::Number, 5}, {"bypass_open", Kind::Null}},
			{{"hold_time", Kind::Number, 0}, {"intake_temperature", Kind::Number, 5}},
			{{"hold_time", Kind::Null}, {"intake_temperature", Kind::Number, 5}},
			{{"hold_time", Kind::Number, NAN}, {"intake_temperature", Kind::Number, 5}}})
		TEST_ASSERT_TRUE(!parse(bad, o).empty());
}

static void test_dns_answers() {
	const auto query = [](uint8_t type, std::string_view after = "") {
		std::vector<uint8_t> q = {0x12, 0x34, 0x01, 0x00, 0, 1, 0, 0, 0, 0, 0, static_cast<uint8_t>(!after.empty())};
		for (const char c : std::string_view("\5apple\3com\0\0", 12))
			q.push_back(static_cast<uint8_t>(c));
		q.insert(q.end(), {type, 0, 1});
		q.insert(q.end(), after.begin(), after.end());
		return q;
	};
	const std::array<uint8_t, 4> address = {192, 168, 4, 1};
	const auto a = answerDns(query(1), address);
	TEST_ASSERT_EQUAL(query(1).size() + 16, a.size());
	const uint8_t head[] = {0x12, 0x34, 0x85, 0x00, 0, 1, 0, 1, 0, 0, 0, 0};
	TEST_ASSERT_EQUAL_HEX8_ARRAY(head, a.data(), sizeof head);
	const uint8_t record[] = {0xC0, 0x0C, 0, 1, 0, 1, 0, 0, 0, 0, 0, 4, 192, 168, 4, 1};
	TEST_ASSERT_EQUAL_HEX8_ARRAY(record, a.data() + a.size() - sizeof record, sizeof record);
	TEST_ASSERT_TRUE(answerDns(query(1, "an extra record"), address) == a);
	for (const uint8_t type : {28, 65}) { // IPv6, HTTPS
		const auto none = answerDns(query(type), address);
		TEST_ASSERT_EQUAL(query(type).size(), none.size());
		TEST_ASSERT_EQUAL(0, none[7]);
	}
	auto bad = query(1);
	for (size_t size = 0; size < bad.size(); size++)
		TEST_ASSERT_EQUAL(0, answerDns(std::span(bad).first(size), address).size());
	bad[2] = 0x81; // an answer
	TEST_ASSERT_EQUAL(0, answerDns(bad, address).size());
	bad = query(1);
	bad[5] = 2; // two questions
	TEST_ASSERT_EQUAL(0, answerDns(bad, address).size());
	bad = query(1);
	bad[12] = 0xC0; // a pointer instead of a name
	TEST_ASSERT_EQUAL(0, answerDns(bad, address).size());
	TEST_ASSERT_EQUAL(0, answerDns(std::vector<uint8_t>(600, 1), address).size());
}

static void test_app_image() {
	std::vector<uint8_t> app(kAppImageStart);
	app[0] = 0xE9;
	app[32] = 0x32, app[33] = 0x54, app[34] = 0xCD, app[35] = 0xAB;
	TEST_ASSERT_TRUE(isAppImage(app.data(), app.size()));
	TEST_ASSERT_FALSE(isAppImage(app.data(), app.size() - 1));
	TEST_ASSERT_FALSE(isAppImage(nullptr, 0));
	auto bad = app;
	bad[0] = 'P'; // a zip file
	TEST_ASSERT_FALSE(isAppImage(bad.data(), bad.size()));
	bad = app;
	bad[12] = 9; // the ESP32-S3
	TEST_ASSERT_FALSE(isAppImage(bad.data(), bad.size()));
	bad = app;
	bad[32] = 0x50; // a bootloader
	TEST_ASSERT_FALSE(isAppImage(bad.data(), bad.size()));
}

int main() {
	UNITY_BEGIN();
	RUN_TEST(test_a_message);
	RUN_TEST(test_lines_that_change_between_two_samples);
	RUN_TEST(test_no_acknowledge_and_a_second_start);
	RUN_TEST(test_a_broken_or_long_message);
	RUN_TEST(test_first_messages);
	RUN_TEST(test_origin);
	RUN_TEST(test_own_host);
	RUN_TEST(test_domains);
	RUN_TEST(test_dns_answers);
	RUN_TEST(test_app_image);
	RUN_TEST(test_json);
	RUN_TEST(test_json_is_valid_utf8);
	RUN_TEST(test_mqtt_settings);
	RUN_TEST(test_ip_address);
	RUN_TEST(test_record);
	RUN_TEST(test_discovery);
	RUN_TEST(test_override_entities);
	RUN_TEST(test_override_commands);
	RUN_TEST(test_zone_commands);
	RUN_TEST(test_setting_commands);
	RUN_TEST(test_setting_entities);
	return UNITY_END();
}
