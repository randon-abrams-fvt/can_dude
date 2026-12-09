#pragma once

#include <array>
#include <chrono>
#include <cstdint>
#include <filesystem>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <vector>

namespace can_dude {

struct Frame {
    std::uint32_t id{};
    bool extended{};
    std::uint8_t size{};
    alignas(8) std::array<std::uint8_t, 8> data{};
};

struct Signal {
    std::string name;
    std::string unit;
    double initial_value{};
};

struct Message {
    std::uint32_t id{};
    bool extended{};
    std::string name;
    std::uint8_t size{};
    std::chrono::milliseconds cycle_time{250};
    std::vector<Signal> signals;
    std::string unsupported_reason;
};

// Only active multiplexed signals produce samples; indices refer to Message::signals.
struct Sample {
    std::size_t signal{};
    double value{};
};

class Database {
public:
    static std::shared_ptr<const Database> load(const std::filesystem::path& path);
    static std::shared_ptr<const Database> parse(const std::string& text);
    ~Database();
    const std::vector<Message>& messages() const noexcept;
    std::size_t find(std::uint32_t id, bool extended) const;
    std::optional<std::size_t> try_find(std::uint32_t id, bool extended) const;
    void decode(std::size_t message, const Frame& frame, std::vector<Sample>& output) const;
    Frame encode(std::size_t message, std::span<const double> values) const;

private:
    struct Impl;
    explicit Database(std::unique_ptr<Impl> impl);
    std::unique_ptr<Impl> impl_;
};

}
