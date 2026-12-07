#pragma once

#include "can_dude/config.hpp"
#include "can_dude/session.hpp"

#include <condition_variable>
#include <deque>
#include <mutex>
#include <thread>

namespace can_dude {

struct TraceEntry {
    Frame frame;
    double seconds{};
    bool transmit{};
};

struct PlotPoint {
    double seconds{};
    double value{};
};

struct Snapshot {
    bool connected{};
    bool running{};
    ConnectionSettings connection;
    std::vector<MessageState> states;
    std::vector<TraceEntry> trace;
    std::vector<PlotPoint> plot;
    std::size_t removed_trace_entries{};
    std::size_t removed_plot_points{};
};

// First transport is loopback-only: no SDK calls or hardware access.
class Engine {
public:
    Engine();
    ~Engine();
    void load(std::shared_ptr<const Database> database);
    // Connection and run state are independent of the DBC. Connect throws for adapters
    // without a transport, and Start requires a connection. Loading a DBC keeps both.
    void connect(const ConnectionSettings& settings);
    void disconnect();
    void start();
    void stop();
    void set_decode(std::size_t message, bool enabled);
    void set_simulate(std::size_t message, bool enabled);
    void set_value(std::size_t message, std::size_t signal, double value);
    void set_cycle_time(std::size_t message, std::chrono::milliseconds interval);
    void select_plot(std::size_t message, std::size_t signal);
    Snapshot snapshot() const;

private:
    void run(std::stop_token stop);
    void append_trace(const Frame& frame, double seconds, bool transmit);
    Session& require_session();
    bool active() const noexcept { return connected_ && running_; }
    ConnectionSettings connection_;
    bool connected_{};
    bool running_{};
    mutable std::mutex mutex_;
    std::condition_variable_any wake_;
    std::unique_ptr<Session> session_;
    std::deque<TraceEntry> trace_;
    std::deque<PlotPoint> plot_;
    std::optional<std::pair<std::size_t, std::size_t>> plotted_;
    std::size_t removed_trace_entries_{};
    std::size_t removed_plot_points_{};
    Session::Clock::time_point origin_{Session::Clock::now()};
    std::jthread worker_;
};

}
