#include "can_dude/engine.hpp"

#include <stdexcept>

namespace can_dude {

Engine::Engine() : worker_([this](std::stop_token stop) { run(stop); }) {}

Engine::~Engine() {
    worker_.request_stop();
    wake_.notify_all();
    worker_.join();
}

void Engine::load(std::shared_ptr<const Database> database) {
    auto replacement = std::make_unique<Session>(std::move(database));
    std::lock_guard lock(mutex_);
    session_ = std::move(replacement);
    trace_.clear();
    plot_.clear();
    plotted_.reset();
    removed_trace_entries_ = 0;
    removed_plot_points_ = 0;
    origin_ = Session::Clock::now();
}

Session& Engine::require_session() {
    if (!session_) {
        throw std::runtime_error("Load a DBC first");
    }
    return *session_;
}

void Engine::connect_loopback(bool connected) {
    std::lock_guard lock(mutex_);
    require_session().set_connected(connected);
    wake_.notify_all();
}

void Engine::set_decode(std::size_t message, bool enabled) {
    std::lock_guard lock(mutex_);
    require_session().set_decode(message, enabled);
}

void Engine::set_simulate(std::size_t message, bool enabled) {
    std::lock_guard lock(mutex_);
    require_session().set_simulate(message, enabled);
    wake_.notify_all();
}

void Engine::set_value(std::size_t message, std::size_t signal, double value) {
    std::lock_guard lock(mutex_);
    require_session().set_value(message, signal, value);
}

void Engine::set_cycle_time(std::size_t message, std::chrono::milliseconds interval) {
    std::lock_guard lock(mutex_);
    require_session().set_cycle_time(message, interval);
}

void Engine::select_plot(std::size_t message, std::size_t signal) {
    std::lock_guard lock(mutex_);
    // Validate the selection before the worker accesses it.
    (void)require_session().states().at(message).values.at(signal);
    plotted_ = {message, signal};
    plot_.clear();
    removed_plot_points_ = 0;
}

Snapshot Engine::snapshot() const {
    std::lock_guard lock(mutex_);
    Snapshot result;
    if (session_) {
        result.connected = session_->connected();
        result.states = session_->states();
    }
    result.trace.assign(trace_.begin(), trace_.end());
    result.plot.assign(plot_.begin(), plot_.end());
    result.removed_trace_entries = removed_trace_entries_;
    result.removed_plot_points = removed_plot_points_;
    return result;
}

void Engine::append_trace(const Frame& frame, double seconds, bool transmit) {
    if (trace_.size() == 1024) {
        trace_.pop_front();
        ++removed_trace_entries_;
    }
    trace_.push_back({frame, seconds, transmit});
}

void Engine::run(std::stop_token stop) {
    std::unique_lock lock(mutex_);
    while (!stop.stop_requested()) {
        if (!session_ || !session_->connected()) {
            wake_.wait(lock, stop, [&] { return session_ && session_->connected(); });
            continue;
        }
        if (session_) {
            const auto now = Session::Clock::now();
            const auto seconds = std::chrono::duration<double>(now - origin_).count();
            session_->tick(now, [&](const Frame& frame) {
                append_trace(frame, seconds, true);
                append_trace(frame, seconds, false);
                session_->receive(frame);
                if (plotted_) {
                    const auto message = session_->database().find(frame.id, frame.extended);
                    if (message == plotted_->first) {
                        for (const auto& sample : session_->states()[message].latest) {
                            if (sample.signal == plotted_->second) {
                                if (plot_.size() == 2048) {
                                    plot_.pop_front();
                                    ++removed_plot_points_;
                                }
                                plot_.push_back({seconds, sample.value});
                            }
                        }
                    }
                }
            });
        }
        wake_.wait_for(lock, stop, std::chrono::milliseconds(1), [] { return false; });
    }
}

}
