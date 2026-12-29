/*
 * SPDX-FileCopyrightText: 2026 Hopstone contributors
 *
 * SPDX-License-Identifier: GPL-3.0-only
 */

#include "check.h"
#include "line_framer.h"
#include "protocol.h"

#include <nlohmann/json.hpp>

using namespace engine;
using Json = nlohmann::json;

namespace {

template <typename T> T parse(const std::string& line) {
    const auto result = parse_event(line);
    if (!result.event || !std::holds_alternative<T>(*result.event)) {
        check::report(__FILE__, __LINE__, "wrong event for: " + line + " (" + result.ignored + ")");
        return {};
    }
    return std::get<T>(*result.event);
}

bool ignored(const std::string& line) {
    return !parse_event(line).event;
}

std::string event(const std::string& fields) {
    return R"({"backend":"quickshare",)" + fields + "}";
}

} // namespace

TEST(framer_joins_partial_lines_and_splits_joined_ones) {
    LineFramer framer;
    CHECK(framer.feed("{\"a\"").empty());
    CHECK(framer.feed(":1}").empty());
    const auto lines = framer.feed("\n{\"b\":2}\r\n\n{\"c\"");
    CHECK_EQ(lines.size(), std::size_t{2});
    CHECK_EQ(lines.at(0), "{\"a\":1}");
    CHECK_EQ(lines.at(1), "{\"b\":2}");
    CHECK_EQ(framer.feed(":3}\n").at(0), "{\"c\":3}");
    CHECK_EQ(framer.take_dropped(), std::size_t{0});
}

TEST(framer_handles_one_byte_at_a_time) {
    LineFramer framer;
    std::vector<std::string> lines;
    for (const char c : std::string("ü\nab\n")) {
        for (auto& line : framer.feed({&c, 1})) {
            lines.push_back(line);
        }
    }
    CHECK_EQ(lines.size(), std::size_t{2});
    CHECK_EQ(lines.at(0), "ü");
}

TEST(framer_drops_oversized_lines_and_recovers) {
    LineFramer framer(10);
    CHECK(framer.feed("0123456789").empty());
    CHECK(framer.feed("0").empty());
    CHECK(framer.feed(std::string(1000, 'x')).empty());
    const auto lines = framer.feed("tail\nnext\n");
    CHECK_EQ(lines.size(), std::size_t{1});
    CHECK_EQ(lines.at(0), "next");
    CHECK_EQ(framer.take_dropped(), std::size_t{1});
    CHECK_EQ(framer.take_dropped(), std::size_t{0});
    CHECK_EQ(framer.feed("0123456789\n").size(), std::size_t{1});
}

TEST(framer_accepts_a_long_line_within_the_limit) {
    LineFramer framer;
    const std::string line(3 * 1024 * 1024, 'x');
    CHECK(framer.feed(line).empty());
    CHECK_EQ(framer.feed("\n").at(0).size(), line.size());
}

TEST(documented_examples_parse) {
    const auto ready = parse<Ready>(event(
        R"("event":"ready","protocol":1,"name":"Cardputer","download_dir":"/home/pi/Downloads/Hopstone")"));
    CHECK_EQ(ready.protocol, 1);
    CHECK_EQ(ready.name, "Cardputer");
    CHECK_EQ(ready.download_dir, "/home/pi/Downloads/Hopstone");

    const auto device =
        parse<Device>(event(R"("event":"device","id":"d1","name":"Pixel","kind":"phone","via":"wifi")"));
    CHECK_EQ(device.id, "d1");
    CHECK(device.kind == DeviceKind::Phone);
    CHECK(device.via == Via::Wifi);

    CHECK_EQ(parse<Waiting>(event(R"("event":"waiting","transfer":"t1","pin":"4821")")).pin, "4821");

    const auto progress = parse<Progress>(
        event(R"("event":"progress","transfer":"t1","direction":"send","done":524288,"total":1572309)"));
    CHECK_EQ(progress.done, 524288U);
    CHECK_EQ(progress.total, 1572309U);

    const auto result = parse<Result>(event(
        R"("event":"result","transfer":"t1","direction":"send","code":"done","reason":null,"message":"Sent","paths":[],"text":null)"));
    CHECK(result.code == ResultCode::Done);
    CHECK(result.reason == FailureReason::None);
    CHECK(!result.text);
}

TEST(network_and_request_parse) {
    const auto offline =
        parse<Network>(event(R"("event":"network","wifi":null,"lan":false,"bluetooth":true)"));
    CHECK(!offline.wifi);
    CHECK(!offline.lan);
    CHECK(offline.bluetooth);
    CHECK_EQ(
        parse<Network>(event(R"("event":"network","wifi":"Home","lan":true,"bluetooth":true)")).wifi.value(),
        "Home");

    const auto request = parse<Request>(event(
        R"("event":"request","transfer":"i1","from":"Pixel","kind":"link","pin":"1","files":["a",7,"b"],"bytes":5,"preview":"x","free_bytes":9,"fits":true)"));
    CHECK(request.kind == PayloadKind::Link);
    CHECK_EQ(request.files.size(), std::size_t{2});
    CHECK_EQ(request.preview.value(), "x");
    CHECK(request.fits);
}

TEST(every_reason_and_code_is_known) {
    const std::vector<std::pair<std::string, FailureReason>> reasons = {
        {"disconnected", FailureReason::Disconnected},
        {"needs_wifi", FailureReason::NeedsWifi},
        {"no_space", FailureReason::NoSpace},
        {"not_found", FailureReason::NotFound},
        {"busy", FailureReason::Busy},
        {"internal", FailureReason::Internal},
        {"something new", FailureReason::Internal},
    };
    for (const auto& [text, reason] : reasons) {
        const auto result = parse<Result>(
            event(R"("event":"result","transfer":"t","code":"failed","reason":")" + text + "\""));
        CHECK(result.code == ResultCode::Failed);
        CHECK(result.reason == reason);
    }
    CHECK(parse<Result>(event(R"("event":"result","transfer":"t","code":"declined")")).code ==
          ResultCode::Declined);
    CHECK(parse<Result>(event(R"("event":"result","transfer":"t","code":"cancelled")")).code ==
          ResultCode::Cancelled);
    CHECK(parse<Error>(event(R"("event":"error","code":"startup","message":"x")")).code ==
          ErrorCode::Startup);
    CHECK(parse<Error>(event(R"("event":"error","code":"bluetooth_off")")).code == ErrorCode::BluetoothOff);
    CHECK(parse<Error>(event(R"("event":"error","code":"bad_command")")).code == ErrorCode::BadCommand);
}

TEST(unknown_and_broken_messages_are_ignored) {
    CHECK(ignored(""));
    CHECK(ignored("not json"));
    CHECK(ignored("[1,2]"));
    CHECK(ignored("{\"backend\":\"quickshare\""));
    CHECK(ignored(event(R"("event":"weather","sunny":true)")));
    CHECK(ignored(R"({"backend":"airdrop","event":"ready"})"));
    CHECK(ignored(R"({"event":"ready"})"));
    CHECK(ignored(event(R"("event":"device","name":"no id")")));
    CHECK(ignored(event(R"("event":"result","code":"done")")));
    CHECK(ignored(event(R"("event":42)")));
    CHECK(ignored(std::string(100000, '[')));
}

TEST(wrong_types_and_numbers_are_survived) {
    const auto progress = parse<Progress>(
        event(R"("event":"progress","transfer":"t","done":-5,"total":1e300,"extra":{"a":[1]})"));
    CHECK_EQ(progress.done, 0U);
    CHECK_EQ(progress.total, UINT64_MAX);
    const auto request = parse<Request>(event(
        R"("event":"request","transfer":"t","from":{"a":1},"files":"x","bytes":"many","free_bytes":null,"fits":"yes")"));
    CHECK_EQ(request.from, "");
    CHECK(request.files.empty());
    CHECK_EQ(request.bytes, 0U);
}

TEST(missing_fits_is_worked_out_from_the_sizes) {
    CHECK(!parse<Request>(event(R"("event":"request","transfer":"t","bytes":10,"free_bytes":9)")).fits);
}

TEST(invalid_utf8_does_not_lose_the_message) {
    const auto device =
        parse<Device>(event("\"event\":\"device\",\"id\":\"d\",\"name\":\"a\xFF\xFE z\",\"via\":\"wifi\""));
    CHECK_EQ(device.name, "a\uFFFD\uFFFD z");
}

TEST(commands_match_the_protocol) {
    const auto decode = [](const Command& command) {
        const auto line = encode_command(command);
        CHECK_EQ(line.find('\n'), line.size() - 1);
        const auto message = Json::parse(line);
        CHECK_EQ(message.at("backend").get<std::string>(), "quickshare");
        return message;
    };
    CHECK_EQ(decode(Discover{true}), Json::parse(R"({"backend":"quickshare","cmd":"discover","on":true})"));
    CHECK_EQ(
        decode(Send{"t1", "d1", {"/home/pi/a.jpg", "/home/pi/a\nb \"ü\".jpg"}}),
        Json::parse(
            R"({"backend":"quickshare","cmd":"send","transfer":"t1","device":"d1","files":["/home/pi/a.jpg","/home/pi/a\nb \"ü\".jpg"]})"));
    CHECK_EQ(decode(Accept{"i"}), Json::parse(R"({"backend":"quickshare","cmd":"accept","transfer":"i"})"));
    CHECK_EQ(decode(Decline{"i"}), Json::parse(R"({"backend":"quickshare","cmd":"decline","transfer":"i"})"));
    CHECK_EQ(decode(Cancel{"i"}), Json::parse(R"({"backend":"quickshare","cmd":"cancel","transfer":"i"})"));
    CHECK_EQ(decode(SetVisibility{false}),
             Json::parse(R"({"backend":"quickshare","cmd":"set_visibility","visible":false})"));
    CHECK_EQ(decode(Configure{"Zero", std::nullopt}),
             Json::parse(R"({"backend":"quickshare","cmd":"configure","name":"Zero"})"));
    CHECK(!encode_command(Send{"t", "d", {"/bad\xFF"}}).empty());
}
