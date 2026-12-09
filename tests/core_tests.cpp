#include "can_dude/config.hpp"
#include "can_dude/engine.hpp"
#include "can_dude/pcan_transport.hpp"

#include <cmath>
#include <cstdio>
#include <fstream>
#include <iostream>
#include <deque>
#include <functional>
#include <limits>
#include <mutex>
#include <stdexcept>
#include <string>
#include <thread>
#include <vector>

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
    session.set_decode(index, true);
    session.receive({0x7FF, false, 0, {}});
    session.receive({0x123, true, 8, {}});
    check(session.states()[index].error.empty(), "Frames outside the DBC must be ignored");
    auto truncated = sent.front();
    truncated.size = 1;
    session.receive(truncated);
    check(!session.states()[index].error.empty() && session.states()[index].latest.empty(),
          "A frame that does not fit its message must be reported, not thrown");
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
#ifndef _WIN32
    rejects([&] { engine.connect({"PCAN_USBBUS1", 500000}); }, "PCAN must report it is unavailable");
#endif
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

struct FakeBus {
    std::mutex mutex;
    std::deque<can_dude::Frame> incoming;
    std::vector<can_dude::Frame> sent;
    std::string fault;
    int open{};
};

class FakeTransport final : public can_dude::Transport {
public:
    explicit FakeTransport(std::shared_ptr<FakeBus> bus) : bus_(std::move(bus)) {
        ++bus_->open;
    }
    ~FakeTransport() override {
        std::lock_guard lock(bus_->mutex);
        --bus_->open;
    }
    void send(const can_dude::Frame& frame) override {
        std::lock_guard lock(bus_->mutex);
        bus_->sent.push_back(frame);
    }
    std::optional<can_dude::Frame> receive() override {
        std::lock_guard lock(bus_->mutex);
        if (!bus_->fault.empty()) {
            throw std::runtime_error(bus_->fault);
        }
        if (bus_->incoming.empty()) {
            return std::nullopt;
        }
        auto frame = bus_->incoming.front();
        bus_->incoming.pop_front();
        return frame;
    }

private:
    std::shared_ptr<FakeBus> bus_;
};

template <typename Condition>
bool eventually(Condition condition) {
    const auto deadline = can_dude::Session::Clock::now() + std::chrono::seconds(2);
    while (!condition()) {
        if (can_dude::Session::Clock::now() > deadline) {
            return false;
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(2));
    }
    return true;
}

void injected_transport(const std::shared_ptr<const can_dude::Database>& database) {
    using namespace std::chrono_literals;
    const can_dude::ConnectionSettings settings{"fake", 500000};
    const auto push = [](FakeBus& bus, const can_dude::Frame& frame) {
        std::lock_guard lock(bus.mutex);
        bus.incoming.push_back(frame);
    };
    const auto index = database->find(0x123, false);
    const auto known = database->encode(index, std::vector<double>{-12, 2748});
    const can_dude::Frame unknown{0x7FE, false, 2, {1, 2}};

    can_dude::Engine failing([](const can_dude::ConnectionSettings&) -> std::unique_ptr<can_dude::Transport> {
        throw std::runtime_error("No adapter");
    });
    rejects([&] { failing.connect(settings); }, "A factory failure must reach the caller");
    check(!failing.snapshot().connected, "A failed connect must leave the engine disconnected");

    auto bus = std::make_shared<FakeBus>();
    can_dude::Engine engine([&](const can_dude::ConnectionSettings&) {
        return std::make_unique<FakeTransport>(bus);
    });
    push(*bus, known);
    engine.connect(settings);
    engine.start();
    std::this_thread::sleep_for(50ms);
    check(engine.snapshot().trace.empty(), "Start must discard frames queued before it");
    push(*bus, unknown);
    check(eventually([&] { return engine.snapshot().trace.size() == 1; }),
          "Raw frames must be traced without a DBC");
    check(!engine.snapshot().trace[0].transmit && engine.snapshot().trace[0].frame.id == 0x7FE,
          "Received frames must be traced as RX");

    engine.load(database);
    engine.select_plot(index, 0);
    push(*bus, unknown);
    push(*bus, known);
    check(eventually([&] { return !engine.snapshot().plot.empty(); }),
          "A received frame must decode and plot");
    auto snapshot = engine.snapshot();
    check(snapshot.trace.size() == 3 && snapshot.states[index].latest.size() == 2 &&
          snapshot.states[index].error.empty() && snapshot.connected && snapshot.running,
          "An unknown ID must be traced without disturbing decoding or the connection");

    engine.set_simulate(index, true);
    check(eventually([&] {
        std::lock_guard lock(bus->mutex);
        return !bus->sent.empty();
    }), "Simulated frames must reach the transport");
    {
        std::lock_guard lock(bus->mutex);
        check(bus->sent.front().id == 0x123, "The transmitted frame must be the encoded message");
    }
    check(eventually([&] {
        const auto trace = engine.snapshot().trace;
        return !trace.empty() && trace.back().transmit;
    }), "Transmitted frames must be traced as TX");

    {
        std::lock_guard lock(bus->mutex);
        bus->fault = "Bus off";
    }
    check(eventually([&] { return !engine.snapshot().connected; }), "A receive fault must disconnect");
    snapshot = engine.snapshot();
    check(snapshot.error == "Bus off" && !snapshot.running, "A receive fault must be reported");
    {
        std::lock_guard lock(bus->mutex);
        check(bus->open == 0, "A receive fault must release the transport");
        bus->fault.clear();
    }
    engine.connect(settings);
    check(engine.snapshot().error.empty() && engine.snapshot().connected,
          "Reconnecting must clear the fault");
}

struct FakePcan {
    inline static std::vector<std::uint16_t> initialized;
    inline static std::vector<std::uint16_t> uninitialized;
    inline static std::vector<can_dude::PcanMsg> written;
    inline static std::deque<std::pair<std::uint32_t, can_dude::PcanMsg>> reads;
    inline static std::uint32_t init_status = 0;
    inline static std::uint32_t write_status = 0;
    inline static std::uint16_t baud_code = 0;

    static void reset() {
        initialized.clear();
        uninitialized.clear();
        written.clear();
        reads.clear();
        init_status = write_status = 0;
    }
    static can_dude::PcanApi api() {
        return {
            [](std::uint16_t channel, std::uint16_t baud) -> std::uint32_t {
                initialized.push_back(channel);
                baud_code = baud;
                return init_status;
            },
            [](std::uint16_t channel) -> std::uint32_t {
                uninitialized.push_back(channel);
                return 0;
            },
            [](std::uint16_t, can_dude::PcanMsg* message) -> std::uint32_t {
                if (reads.empty()) {
                    return 0x20;
                }
                const auto [status, value] = reads.front();
                reads.pop_front();
                *message = value;
                return status;
            },
            [](std::uint16_t, can_dude::PcanMsg* message) -> std::uint32_t {
                written.push_back(*message);
                return write_status;
            },
            [](std::uint32_t status, char* buffer) -> std::uint32_t {
                std::snprintf(buffer, 256, "fake text for %u", static_cast<unsigned>(status));
                return 0;
            }};
    }
};

can_dude::PcanMsg pcan_message(std::uint32_t id, std::uint8_t type, std::uint8_t len,
                               std::uint8_t first = 0) {
    can_dude::PcanMsg message{};
    message.id = id;
    message.type = type;
    message.len = len;
    message.data[0] = first;
    return message;
}

void pcan_transport() {
    FakePcan::reset();
    {
        can_dude::PcanTransport transport(FakePcan::api(), 0x52, 250000);
        check(FakePcan::initialized == std::vector<std::uint16_t>{0x52} && FakePcan::baud_code == 0x011C,
              "The channel must be opened at the requested baud");
        check(!transport.receive(), "An empty queue must yield nullopt");

        transport.send({0x123, false, 3, {1, 2, 3}});
        transport.send({0x18FEF100, true, 8, {9, 9, 9, 9, 9, 9, 9, 8}});
        check(FakePcan::written.size() == 2 && FakePcan::written[0].id == 0x123 &&
              FakePcan::written[0].type == 0 && FakePcan::written[0].len == 3 &&
              FakePcan::written[0].data[2] == 3 && FakePcan::written[1].type == 2 &&
              FakePcan::written[1].id == 0x18FEF100 && FakePcan::written[1].data[7] == 8,
              "Frames must map to TPCANMsg with the extended flag");
        rejects([&] { transport.send({1, false, 9, {}}); }, "Oversized payloads must not be sent");
        FakePcan::write_status = 0x1;
        rejects([&] { transport.send({1, false, 0, {}}); }, "Write failures must surface");

        for (const std::uint8_t type : {0x01, 0x04, 0x08, 0x10, 0x20, 0x40, 0x80}) {
            FakePcan::reads.push_back({0, pcan_message(0x5, type, 1)});
        }
        FakePcan::reads.push_back({0, pcan_message(0x1ABCDEF, 0x02, 2, 0x77)});
        const auto received = transport.receive();
        check(received && received->id == 0x1ABCDEF && received->extended && received->size == 2 &&
              received->data[0] == 0x77, "Non-data frames must be skipped before the next data frame");
        check(!transport.receive(), "Skipped frames must not be returned later");

        FakePcan::reads.push_back({0x4, pcan_message(0, 0, 0)});
        try {
            transport.receive();
            check(false, "A bus status must throw");
        } catch (const std::runtime_error& error) {
            check(std::string(error.what()).find("fake text for 4") != std::string::npos,
                  "The SDK error text must be surfaced");
        }
        FakePcan::reads.push_back({0, pcan_message(1, 0, 9)});
        rejects([&] { transport.receive(); }, "A frame longer than 8 bytes must be rejected");
    }
    check(FakePcan::uninitialized == std::vector<std::uint16_t>{0x52},
          "Destruction must uninitialize the channel");

    FakePcan::reset();
    FakePcan::init_status = 0x4000;
    try {
        can_dude::PcanTransport transport(FakePcan::api(), 0x51, 500000);
        check(false, "A failed initialize must throw");
    } catch (const std::runtime_error& error) {
        check(std::string(error.what()).find("fake text for 16384") != std::string::npos,
              "Initialization errors must carry the SDK text");
    }
    check(FakePcan::uninitialized.empty(), "A transport that never opened must not uninitialize");
    rejects([] { can_dude::PcanTransport(FakePcan::api(), 0x51, 123456); }, "Unsupported bauds must fail");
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
        injected_transport(database);
        pcan_transport();
        std::cout << "Core codec, defaults, validation, and scheduling tests passed\n";
        return 0;
    } catch (const std::exception& error) {
        std::cerr << "Test failure: " << error.what() << '\n';
        return 1;
    }
}
