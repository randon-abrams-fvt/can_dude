#include "can_dude/database.hpp"

#include <dbcppp/Network.h>

#include <cmath>
#include <fstream>
#include <limits>
#include <optional>
#include <sstream>
#include <stdexcept>
#include <unordered_map>
#include <unordered_set>

namespace can_dude {
namespace {

using DbcSignal = dbcppp::ISignal;

std::uint64_t key(std::uint32_t id, bool extended) {
    return id | (static_cast<std::uint64_t>(extended) << 32);
}

template <typename Range>
std::optional<double> attribute(Range attributes, const std::string& name) {
    for (const auto& attr : attributes) {
        if (attr.Name() != name) {
            continue;
        }
        if (const auto* integer = std::get_if<std::int64_t>(&attr.Value())) {
            return static_cast<double>(*integer);
        }
        if (const auto* number = std::get_if<double>(&attr.Value())) {
            if (!std::isfinite(*number)) {
                throw std::runtime_error(name + " must be finite");
            }
            return *number;
        }
        throw std::runtime_error(name + " must be numeric");
    }
    return std::nullopt;
}

std::uint64_t signal_mask(const DbcSignal& signal, std::size_t message_bits) {
    std::uint64_t mask = 0;
    auto bit = signal.StartBit();
    for (std::uint64_t i = 0; i < signal.BitSize(); ++i) {
        if (bit >= message_bits) {
            throw std::runtime_error("Signal exceeds message payload: " + signal.Name());
        }
        mask |= std::uint64_t{1} << bit;
        if (signal.ByteOrder() == DbcSignal::EByteOrder::LittleEndian) {
            ++bit;
        } else {
            bit = bit % 8 == 0 ? bit + 15 : bit - 1;
        }
    }
    return mask;
}

std::uint64_t checked_raw(const DbcSignal& signal, double value) {
    if (!std::isfinite(value)) {
        throw std::runtime_error(signal.Name() + ": value must be finite");
    }
    // [0|0] is commonly used for unspecified physical limits.
    if (signal.Minimum() < signal.Maximum() &&
        (value < signal.Minimum() || value > signal.Maximum())) {
        throw std::runtime_error(signal.Name() + ": value outside DBC physical limits");
    }
    const auto raw = std::round(
        (static_cast<long double>(value) - signal.Offset()) / signal.Factor());
    const bool is_signed = signal.ValueType() == DbcSignal::EValueType::Signed;
    const auto limit = std::ldexp(1.0L, static_cast<int>(signal.BitSize()) - (is_signed ? 1 : 0));
    if (!std::isfinite(raw) || (is_signed ? raw < -limit : raw < 0) || raw >= limit) {
        throw std::runtime_error(signal.Name() + ": value cannot be encoded in signal bits");
    }
    if (is_signed) {
        return static_cast<std::uint64_t>(static_cast<std::int64_t>(raw));
    }
    return static_cast<std::uint64_t>(raw);
}

}

struct Database::Impl {
    struct Plan {
        std::vector<const DbcSignal*> signals;
        const DbcSignal* mux{};
        std::size_t mux_index{};
    };
    std::unique_ptr<dbcppp::INetwork> network;
    std::vector<Message> messages;
    std::vector<Plan> plans;
    std::unordered_map<std::uint64_t, std::size_t> lookup;
};

Database::Database(std::unique_ptr<Impl> impl) : impl_(std::move(impl)) {}
Database::~Database() = default;

std::shared_ptr<const Database> Database::load(const std::filesystem::path& path) {
    std::ifstream input(path, std::ios::binary);
    if (!input) {
        throw std::runtime_error("Cannot open DBC: " + path.string());
    }
    std::ostringstream text;
    text << input.rdbuf();
    if (input.bad()) {
        throw std::runtime_error("Cannot read DBC: " + path.string());
    }
    return parse(text.str());
}

std::shared_ptr<const Database> Database::parse(const std::string& text) {
    auto impl = std::make_unique<Impl>();
    std::istringstream input(text);
    impl->network = dbcppp::INetwork::LoadDBCFromIs(input);
    if (!impl->network) {
        throw std::runtime_error("DBC parsing failed; see parser diagnostics");
    }
    const auto default_cycle = attribute(impl->network->AttributeDefaults(), "GenMsgCycleTime");
    const auto default_start = attribute(impl->network->AttributeDefaults(), "GenSigStartValue");
    for (const auto& dbc_message : impl->network->Messages()) {
        const auto dbc_id = dbc_message.Id();
        if (dbc_id > std::numeric_limits<std::uint32_t>::max() || (dbc_id & 0x60000000U)) {
            throw std::runtime_error("Invalid DBC message ID: " + dbc_message.Name());
        }
        Message message;
        message.id = static_cast<std::uint32_t>(dbc_id & 0x1fffffffU);
        message.extended = (dbc_id & 0x80000000U) != 0;
        message.name = dbc_message.Name();
        if (!message.extended && message.id > 0x7ffU) {
            throw std::runtime_error("Standard CAN ID exceeds 11 bits: " + message.name);
        }
        if (!impl->lookup.emplace(key(message.id, message.extended), impl->messages.size()).second) {
            throw std::runtime_error("Duplicate CAN message identity: " + message.name);
        }
        if (dbc_message.MessageSize() > 8) {
            message.unsupported_reason = "Payload exceeds Classical CAN (8 bytes)";
        } else {
            message.size = static_cast<std::uint8_t>(dbc_message.MessageSize());
        }
        const auto cycle = attribute(dbc_message.AttributeValues(), "GenMsgCycleTime").value_or(
            default_cycle.value_or(0));
        if (!std::isfinite(cycle) || cycle < 0 || cycle > 3600000 || std::floor(cycle) != cycle) {
            throw std::runtime_error("Invalid GenMsgCycleTime: " + message.name);
        }
        if (cycle > 0) {
            message.cycle_time = std::chrono::milliseconds{static_cast<int>(cycle)};
        }
        Impl::Plan plan;
        std::vector<std::uint64_t> masks;
        std::unordered_set<std::string> names;
        for (const auto& signal : dbc_message.Signals()) {
            if (!names.insert(signal.Name()).second) {
                throw std::runtime_error("Duplicate signal name in " + message.name);
            }
            if (signal.MultiplexerIndicator() == DbcSignal::EMultiplexer::MuxSwitch) {
                if (plan.mux) {
                    message.unsupported_reason = "Multiple multiplexer switches are not supported yet";
                }
                plan.mux = &signal;
                plan.mux_index = plan.signals.size();
            }
            if (signal.SignalMultiplexerValues_Size() != 0) {
                message.unsupported_reason = "Extended multiplexing is not supported yet";
            }
            if (signal.ExtendedValueType() != DbcSignal::EExtendedValueType::Integer ||
                signal.BitSize() == 0 || signal.BitSize() > 64 ||
                !std::isfinite(signal.Factor()) || signal.Factor() == 0 ||
                !std::isfinite(signal.Offset()) ||
                !std::isfinite(signal.Minimum()) || !std::isfinite(signal.Maximum()) ||
                signal.Minimum() > signal.Maximum()) {
                message.unsupported_reason = "Unsupported or invalid signal definition: " + signal.Name();
            }
            std::uint64_t mask = 0;
            if (message.unsupported_reason.empty()) {
                mask = signal_mask(signal, message.size * 8);
                for (std::size_t previous = 0; previous < masks.size(); ++previous) {
                    const auto& other = *plan.signals[previous];
                    const bool exclusive =
                        signal.MultiplexerIndicator() == DbcSignal::EMultiplexer::MuxValue &&
                        other.MultiplexerIndicator() == DbcSignal::EMultiplexer::MuxValue &&
                        signal.MultiplexerSwitchValue() != other.MultiplexerSwitchValue();
                    if ((mask & masks[previous]) && !exclusive) {
                        message.unsupported_reason = "Overlapping active signals: " + signal.Name();
                    }
                }
            }
            masks.push_back(mask);
            const auto start = attribute(signal.AttributeValues(), "GenSigStartValue").value_or(
                default_start.value_or(std::numeric_limits<double>::quiet_NaN()));
            double physical = 0;
            if (!std::isnan(start)) {
                // GenSigStartValue represents a raw value, not a physical value.
                physical = start * signal.Factor() + signal.Offset();
            }
            message.signals.push_back({signal.Name(), signal.Unit(), physical});
            plan.signals.push_back(&signal);
        }
        for (const auto* signal : plan.signals) {
            if (signal->MultiplexerIndicator() == DbcSignal::EMultiplexer::MuxValue && !plan.mux) {
                message.unsupported_reason = "Multiplexed signal has no switch";
            }
        }
        impl->messages.push_back(std::move(message));
        impl->plans.push_back(std::move(plan));
    }
    if (impl->messages.empty()) {
        throw std::runtime_error("DBC contains no messages");
    }
    return std::shared_ptr<const Database>(new Database(std::move(impl)));
}

const std::vector<Message>& Database::messages() const noexcept { return impl_->messages; }

std::optional<std::size_t> Database::try_find(std::uint32_t id, bool extended) const {
    const auto found = impl_->lookup.find(key(id, extended));
    if (found == impl_->lookup.end()) {
        return std::nullopt;
    }
    return found->second;
}

std::size_t Database::find(std::uint32_t id, bool extended) const {
    const auto found = try_find(id, extended);
    if (!found) {
        throw std::out_of_range("Frame ID and format are not present in the DBC");
    }
    return *found;
}

void Database::decode(std::size_t index, const Frame& frame, std::vector<Sample>& output) const {
    output.clear();
    const auto& message = impl_->messages.at(index);
    const auto& plan = impl_->plans.at(index);
    if (!message.unsupported_reason.empty()) {
        throw std::runtime_error(message.unsupported_reason);
    }
    if (frame.id != message.id || frame.extended != message.extended ||
        frame.size < message.size || frame.size > 8) {
        throw std::runtime_error("Frame identity or payload length does not match the DBC");
    }
    const auto mux_value = plan.mux ? plan.mux->Decode(frame.data.data()) : 0;
    for (std::size_t i = 0; i < plan.signals.size(); ++i) {
        const auto& signal = *plan.signals[i];
        if (signal.MultiplexerIndicator() == DbcSignal::EMultiplexer::MuxValue &&
            signal.MultiplexerSwitchValue() != mux_value) {
            continue;
        }
        output.push_back({i, signal.RawToPhys(signal.Decode(frame.data.data()))});
    }
}

Frame Database::encode(std::size_t index, std::span<const double> values) const {
    const auto& message = impl_->messages.at(index);
    const auto& plan = impl_->plans.at(index);
    if (!message.unsupported_reason.empty()) {
        throw std::runtime_error(message.unsupported_reason);
    }
    if (values.size() != plan.signals.size()) {
        throw std::runtime_error("Signal value count does not match the DBC");
    }
    Frame frame;
    frame.id = message.id;
    frame.extended = message.extended;
    frame.size = message.size;
    const auto mux_value = plan.mux ? checked_raw(*plan.mux, values[plan.mux_index]) : 0;
    for (std::size_t i = 0; i < plan.signals.size(); ++i) {
        const auto& signal = *plan.signals[i];
        if (signal.MultiplexerIndicator() == DbcSignal::EMultiplexer::MuxValue &&
            signal.MultiplexerSwitchValue() != mux_value) {
            continue;
        }
        signal.Encode(checked_raw(signal, values[i]), frame.data.data());
    }
    return frame;
}

}
