#pragma once

#include "can_dude/config.hpp"
#include "can_dude/session.hpp"
#include "can_dude/transport.hpp"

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
    // Set when the transport failed while receiving; the engine is then disconnected.
    std::string error;
};

class Engine {
public:
    explicit Engine(TransportFactory factory = default_transport_factory());
    ~Engine();
    void load(std::shared_ptr<const Database> database);
    // Connection and run state are independent of the DBC. Connect throws when the factory
    // cannot open the adapter, leaving the state unchanged. Start requires a connection and
    // discards frames the adapter queued while stopped. Loading a DBC keeps both.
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
    void receive(const Frame& frame, double seconds);
    void fail(const std::string& error);
    Session& require_session();
    bool active() const noexcept { return connected_ && running_; }
    TransportFactory factory_;
    std::unique_ptr<Transport> transport_;
    std::string error_;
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
