#include "can_dude/config.hpp"
#include "can_dude/engine.hpp"

#include <cmath>
#include <fstream>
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
    session.tick(now + 99ms, send);
    check(sent.size() == 1, "Enabled message should transmit immediately, then wait");
    session.tick(now + 100ms, send);
    session.tick(now + 10s, send);
    check(sent.size() == 3, "Missed deadlines must not create catch-up bursts");
    session.reset_schedule();
    session.tick(now + 10s, send);
    check(sent.size() == 4, "Resetting the schedule must send immediately");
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

void configuration(const std::shared_ptr<const can_dude::Database>& database) {
    using namespace std::chrono_literals;
    const auto directory = std::filesystem::temp_directory_path() / "can_dude_config_test";
    std::filesystem::remove_all(directory);
    const auto path = directory / "nested" / "basic.cfg";
    check(!can_dude::load_config(path), "A missing configuration must not be an error");

    can_dude::Session session(database);
    const auto index = database->find(0x123, false);
    session.set_simulate(index, true);
    session.set_decode(index, false);
    session.set_cycle_time(index, 40ms);
    session.set_value(index, 1, 100);
    const auto original = can_dude::capture_config("/tmp/my dbc/basic.dbc", "abc", *database,
                                                   {"PCAN_USBBUS2", 125000}, session.states());
    can_dude::save_config(path, original);
    const auto loaded = can_dude::load_config(path);
    check(loaded && can_dude::serialize_config(*loaded) == can_dude::serialize_config(original),
          "Configuration must round-trip exactly");
    check(loaded->dbc_path == "/tmp/my dbc/basic.dbc", "Paths with spaces must survive");
    check(!std::filesystem::exists(path.string() + ".tmp"), "Temporary file must be replaced");

    auto restored = can_dude::reconcile(*database, "abc", *loaded);
    check(restored.warnings.empty(), "Matching DBC must restore without warnings");
    check(restored.connection.adapter == "PCAN_USBBUS2" && restored.connection.baud == 125000,
          "Connection settings must be restored");
    const auto& entry = restored.messages[index];
    check(entry && !entry->decode && entry->simulate && entry->cycle_time == 40ms &&
          entry->signals.at(1).value == 100, "Message settings must be restored");

    restored = can_dude::reconcile(*database, "different", *loaded);
    check(!restored.warnings.empty() && restored.messages[index],
          "A changed DBC must warn but still restore matching messages");
    auto renamed = *loaded;
    for (auto& message : renamed.messages) {
        if (message.id == 0x123 && !message.extended) {
            message.name = "Other";
        }
    }
    restored = can_dude::reconcile(*database, "abc", renamed);
    check(!restored.messages[index], "A renamed message must not receive another message's settings");

    rejects([] { can_dude::parse_config("garbage"); }, "Non-config text must fail");
    rejects([] { can_dude::parse_config("can_dude_config 99\n"); }, "Unknown versions must fail");
    rejects([] { can_dude::parse_config("can_dude_config 1\nadapter loopback\n"); },
            "Missing baud must fail");
    rejects([] {
        can_dude::parse_config("can_dude_config 1\nadapter loopback\nbaud 5\nmessage 1 STD x 0 1 A\n");
    }, "Malformed flags must fail");
    {
        std::ofstream(path, std::ios::trunc) << "can_dude_config 1\nbogus 1\n";
    }
    rejects([&] { can_dude::load_config(path); }, "Corrupt files must be reported");

    const auto first = can_dude::config_path_for("/tmp/a/basic.dbc");
    check(first != can_dude::config_path_for("/tmp/b/basic.dbc"), "Same-named DBCs must not share a config");
    check(can_dude::hash_file(std::filesystem::path(FIXTURE_DIR) / "basic.dbc").size() == 16,
          "DBC content hash must be reported");
    std::filesystem::remove_all(directory);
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
    const can_dude::ConnectionSettings loopback{can_dude::kLoopbackAdapter, 250000};
    rejects([&] { engine.connect({"PCAN_USBBUS1", 500000}); }, "PCAN must report it is unavailable");
    rejects([&] { engine.connect({"nonsense", 500000}); }, "Unknown adapters must fail");
    rejects([&] { engine.start(); }, "Start without a connection must fail");
    rejects([&] { engine.set_simulate(0, true); }, "Simulating without a DBC must fail");
    engine.connect(loopback);
    engine.start();
    auto snapshot = engine.snapshot();
    check(snapshot.connected && snapshot.running && snapshot.states.empty(),
          "Connect and Start must work without a DBC");
    engine.stop();
    engine.disconnect();
    check(!engine.snapshot().connected, "Disconnect must work without a DBC");

    engine.load(database);
    const auto index = database->find(0x123, false);
    engine.select_plot(index, 0);
    engine.set_simulate(index, true);
    engine.connect(loopback);
    std::this_thread::sleep_for(20ms);
    check(engine.snapshot().trace.empty(), "Connected but stopped engine must not transmit");
    engine.start();
    snapshot = engine.snapshot();
    check(snapshot.connected && snapshot.running && snapshot.connection.baud == 250000,
          "Snapshot must report connection state and settings");
    const auto deadline = can_dude::Session::Clock::now() + 2s;
    while (snapshot.trace.empty() && can_dude::Session::Clock::now() < deadline) {
        std::this_thread::sleep_for(2ms);
        snapshot = engine.snapshot();
    }
    check(snapshot.trace.size() >= 2 && snapshot.trace[0].transmit && !snapshot.trace[1].transmit,
          "Loopback must retain independent TX and RX trace entries");
    check(!snapshot.plot.empty() && snapshot.plot.front().value == -12,
          "Loopback must deliver decoded values to plotting");
    engine.disconnect();
    const auto count = engine.snapshot().trace.size();
    std::this_thread::sleep_for(20ms);
    check(engine.snapshot().trace.size() == count, "Disconnect must synchronously stop loopback");
    engine.connect(loopback);
    engine.start();
    engine.load(database);
    snapshot = engine.snapshot();
    check(snapshot.connected && snapshot.running && !snapshot.trace.empty() &&
          !snapshot.states[index].simulate && snapshot.plot.empty(),
          "DBC replacement must keep the connection and trace but reset selections and plot");
}

}

int main() {
    try {
        const auto database = can_dude::Database::load(
            std::filesystem::path(FIXTURE_DIR) / "basic.dbc");
        codecs(database);
        scheduling(database);
        configuration(database);
        invalid_dbc();
        background_engine(database);
        std::cout << "Core codec, defaults, validation, and scheduling tests passed\n";
        return 0;
    } catch (const std::exception& error) {
        std::cerr << "Test failure: " << error.what() << '\n';
        return 1;
    }
}
