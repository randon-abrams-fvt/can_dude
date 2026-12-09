#include "can_dude/session.hpp"

#include <stdexcept>
#include <utility>

namespace can_dude {

Session::Session(std::shared_ptr<const Database> database) : database_(std::move(database)) {
    if (!database_) {
        throw std::invalid_argument("Session requires a database");
    }
    for (const auto& message : database_->messages()) {
        MessageState state;
        state.cycle_time = message.cycle_time;
        state.error = message.unsupported_reason;
        for (const auto& signal : message.signals) {
            state.values.push_back(signal.initial_value);
        }
        state.latest.reserve(message.signals.size());
        states_.push_back(std::move(state));
    }
    next_.resize(states_.size());
}

const Database& Session::database() const noexcept { return *database_; }
const std::vector<MessageState>& Session::states() const noexcept { return states_; }

void Session::set_decode(std::size_t message, bool enabled) {
    auto& state = states_.at(message);
    state.decode = enabled;
    if (!enabled) {
        state.latest.clear();
    }
}

void Session::set_simulate(std::size_t message, bool enabled) {
    auto& state = states_.at(message);
    if (enabled) {
        // Validate now, and again when encoding, so invalid values never reach send.
        database_->encode(message, state.values);
    }
    state.simulate = enabled;
    state.error.clear();
    next_.at(message).reset();
}

void Session::set_value(std::size_t message, std::size_t signal, double value) {
    states_.at(message).values.at(signal) = value;
    states_.at(message).error.clear();
}

void Session::set_cycle_time(std::size_t message, std::chrono::milliseconds interval) {
    if (interval.count() <= 0 || interval.count() > 3600000) {
        throw std::invalid_argument("Cycle time must be between 1 and 3600000 ms");
    }
    states_.at(message).cycle_time = interval;
    next_.at(message).reset();
}

void Session::reset_schedule() {
    for (auto& deadline : next_) {
        deadline.reset();
    }
}

void Session::receive(const Frame& frame) {
    // A real bus carries frames the DBC does not describe and frames that do not match it.
    const auto message = database_->try_find(frame.id, frame.extended);
    if (!message) {
        return;
    }
    auto& state = states_[*message];
    if (state.decode) {
        try {
            database_->decode(*message, frame, state.latest);
        } catch (const std::runtime_error& error) {
            state.error = error.what();
        }
    }
}

void Session::tick(Clock::time_point now, const Send& send) {
    for (std::size_t i = 0; i < states_.size(); ++i) {
        auto& state = states_[i];
        if (!state.simulate || (next_[i] && now < *next_[i])) {
            continue;
        }
        // Skip missed periods rather than generating a catch-up burst.
        next_[i] = now + state.cycle_time;
        try {
            send(database_->encode(i, state.values));
            state.error.clear();
        } catch (const std::runtime_error& error) {
            state.error = error.what();
        }
    }
}

}
