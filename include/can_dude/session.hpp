#pragma once

#include "can_dude/database.hpp"

#include <functional>
#include <optional>

namespace can_dude {

struct MessageState {
    bool decode{true};
    bool simulate{false};
    std::chrono::milliseconds cycle_time{250};
    std::vector<double> values;
    std::vector<Sample> latest;
    std::string error;
};

class Session {
public:
    using Clock = std::chrono::steady_clock;
    using Send = std::function<void(const Frame&)>;
    explicit Session(std::shared_ptr<const Database> database);
    const Database& database() const noexcept;
    const std::vector<MessageState>& states() const noexcept;
    void set_decode(std::size_t message, bool enabled);
    void set_simulate(std::size_t message, bool enabled);
    void set_value(std::size_t message, std::size_t signal, double value);
    void set_cycle_time(std::size_t message, std::chrono::milliseconds interval);
    // The next tick sends every enabled message immediately. Call when transmission (re)starts.
    void reset_schedule();
    void receive(const Frame& frame);
    void tick(Clock::time_point now, const Send& send);

private:
    std::shared_ptr<const Database> database_;
    std::vector<MessageState> states_;
    std::vector<std::optional<Clock::time_point>> next_;
};

}
