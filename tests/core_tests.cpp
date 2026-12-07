#include "can_dude/engine.hpp"

#include <cmath>
#include <iostream>
#include <limits>
#include <stdexcept>
#include <string>

namespace {

void check(bool condition, const char* message) {
    if (!condition) {
        throw std::runtime_error(message);
    }
}

template <typename Function>
void rejects(Function function, const char* message) {
    try {
        function();
    } catch (const std::exception&) {
        return;
    }
    throw std::runtime_error(message);
}

void codecs(const std::shared_ptr<const can_dude::Database>& database) {
    const auto mixed = database->find(0x123, false);
    const auto extended = database->find(0x123, true);
    check(mixed != extended, "Standard and extended IDs must be distinct");
    const auto& message = database->messages()[mixed];
    check(message.unsupported_reason.empty(), "Mixed-endian fixture must be supported");
    check(message.cycle_time.count() == 100, "Message cycle time was not loaded");
    check(database->messages()[extended].cycle_time.count() == 250, "Fallback must be 250 ms");
    check(message.signals[0].initial_value == -12, "Start value must be converted from raw");

    const std::vector<double> values{-12, 2748};
    const auto frame = database->encode(mixed, values);
    check(frame.data[0] == 0xfc && frame.data[1] == 0x0f &&
          frame.data[2] == 0xab && frame.data[3] == 0xc0, "Incorrect encoded wire bytes");
    std::vector<can_dude::Sample> decoded;
    database->decode(mixed, frame, decoded);
    check(decoded.size() == 2 && decoded[0].value == -12 &&
          decoded[1].value == 2748, "Signed/scaled/Motorola decode mismatch");
    auto short_frame = frame;
    short_frame.size = 3;
    rejects([&] { database->decode(mixed, short_frame, decoded); }, "Short frame must fail");
    check(decoded.empty(), "Failed decode must not leave stale samples");
    rejects([&] { database->decode(extended, frame, decoded); }, "Wrong format must fail");
    rejects([&] { database->encode(mixed, std::vector<double>{-2000, 0}); }, "Range check failed");
    rejects([&] { database->encode(mixed, std::vector<double>{NAN, 0}); }, "NaN must fail");
    const auto wide = database->find(768, false);
    rejects([&] { database->encode(wide, std::vector<double>{std::ldexp(1.0, 64)}); },
            "64-bit upper bound must be rejected before conversion");
    const auto wide_frame = database->encode(wide, std::vector<double>{std::ldexp(1.0, 63)});
    check(wide_frame.data[7] == 0x80, "64-bit unsigned encoding mismatch");

    const auto mux = database->find(512, false);
    const auto mux_frame = database->encode(mux, std::vector<double>{2, NAN, 42});
    database->decode(mux, mux_frame, decoded);
    check(decoded.size() == 2 && decoded[1].signal == 2 && decoded[1].value == 42,
          "Only the active multiplexed signal should be encoded/decoded");
}

void scheduling(const std::shared_ptr<const can_dude::Database>& database) {
    using namespace std::chrono_literals;
    can_dude::Session session(database);
    const auto index = database->find(0x123, false);
    check(session.states()[index].decode && !session.states()[index].simulate,
          "Legacy tags must not alter decode-all/simulate-none defaults");
    const auto now = can_dude::Session::Clock::time_point{};
    std::vector<can_dude::Frame> sent;
    const auto send = [&](const auto& frame) { sent.push_back(frame); };
    session.set_simulate(index, true);
    session.tick(now, send);
    check(sent.empty(), "Disconnected session must not transmit");
    session.set_connected(true);
    session.tick(now, send);
    session.set_connected(true);
    session.tick(now + 99ms, send);
    check(sent.size() == 1, "Enabled message should transmit immediately, then wait");
    session.tick(now + 100ms, send);
    session.tick(now + 10s, send);
    check(sent.size() == 3, "Missed deadlines must not create catch-up bursts");
    session.set_connected(false);
    session.tick(now + 11s, send);
    check(sent.size() == 3, "Disconnect must stop scheduling");
    session.set_connected(true);
    session.tick(now + 12s, send);
    check(sent.size() == 4, "Reconnect must resume enabled messages");
    session.set_simulate(index, false);
    session.tick(now + 13s, send);
    check(sent.size() == 4, "Disable must stop scheduling");
    session.receive(sent.front());
    check(!session.states()[index].latest.empty(), "Receive must decode selected messages");
    session.set_decode(index, false);
    session.receive(sent.front());
    check(session.states()[index].latest.empty(), "Decode disabled must clear latest samples");
    rejects([&] { session.set_cycle_time(index, 0ms); }, "Zero interval must fail");
    session.set_decode(index, true);
    session.set_simulate(index, true);
    session.set_value(index, 0, std::numeric_limits<double>::infinity());
    session.tick(now + 14s, send);
    check(sent.size() == 4 && !session.states()[index].error.empty(),
          "Invalid live value must block transmission and surface an error");
    session.set_value(index, 0, 0);
    session.tick(now + 15s, [](const auto&) { throw std::runtime_error("Adapter failed"); });
    check(session.states()[index].error == "Adapter failed", "Send errors must be visible");
}

void invalid_dbc() {
    rejects([] { can_dude::Database::parse("not a dbc"); }, "Invalid DBC must fail");
    const auto overlap = can_dude::Database::parse(
        "VERSION \"\"\nNS_ :\nBS_:\nBU_: Node\n"
        "BO_ 1 Bad: 1 Node\n"
        " SG_ A : 0|8@1+ (1,0) [0|0] \"\" Node\n"
        " SG_ B : 0|8@1+ (1,0) [0|0] \"\" Node\n");
    check(!overlap->messages()[0].unsupported_reason.empty(), "Overlaps must be reported");
    rejects([&] { overlap->encode(0, std::vector<double>{0, 0}); },
            "Unsupported messages must not encode");
    rejects([] {
        can_dude::Database::parse(
            "VERSION \"\"\nNS_ :\nBS_:\nBU_: Node\nBO_ 1 Bad: 1 Node\n"
            " SG_ A : 7|8@1+ (1,0) [0|0] \"\" Node\n");
    }, "Out-of-payload signals must fail");
}

void background_engine(const std::shared_ptr<const can_dude::Database>& database) {
    using namespace std::chrono_literals;
    can_dude::Engine engine;
    rejects([&] { engine.connect_loopback(true); }, "Connecting without a DBC must report an error");
    engine.load(database);
    const auto index = database->find(0x123, false);
    engine.select_plot(index, 0);
    engine.set_simulate(index, true);
    engine.connect_loopback(true);
    auto snapshot = engine.snapshot();
    const auto deadline = can_dude::Session::Clock::now() + 2s;
    while (snapshot.trace.empty() && can_dude::Session::Clock::now() < deadline) {
        std::this_thread::sleep_for(2ms);
        snapshot = engine.snapshot();
    }
    check(snapshot.trace.size() >= 2 && snapshot.trace[0].transmit && !snapshot.trace[1].transmit,
          "Loopback must retain independent TX and RX trace entries");
    check(!snapshot.plot.empty() && snapshot.plot.front().value == -12,
          "Loopback must deliver decoded values to plotting");
    engine.connect_loopback(false);
    const auto count = engine.snapshot().trace.size();
    std::this_thread::sleep_for(20ms);
    check(engine.snapshot().trace.size() == count, "Disconnect must synchronously stop loopback");
    engine.load(database);
    snapshot = engine.snapshot();
    check(!snapshot.connected && snapshot.trace.empty() && !snapshot.states[index].simulate,
          "DBC replacement must reset connection, selections and histories");
}

}

int main() {
    try {
        const auto database = can_dude::Database::load(
            std::filesystem::path(FIXTURE_DIR) / "basic.dbc");
        codecs(database);
        scheduling(database);
        invalid_dbc();
        background_engine(database);
        std::cout << "Core codec, defaults, validation, and scheduling tests passed\n";
        return 0;
    } catch (const std::exception& error) {
        std::cerr << "Test failure: " << error.what() << '\n';
        return 1;
    }
}
