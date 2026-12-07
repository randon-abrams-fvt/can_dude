#pragma once

#include "can_dude/session.hpp"

#include <cstdint>
#include <filesystem>
#include <optional>
#include <string>
#include <vector>

namespace can_dude {

inline constexpr const char* kLoopbackAdapter = "loopback";

struct AdapterInfo {
    std::string id;
    std::string label;
    bool implemented{};
};

// Static list for now: loopback plus the PCAN channel names. No SDK discovery yet.
const std::vector<AdapterInfo>& adapters();
const std::vector<std::uint32_t>& baud_rates();

struct ConnectionSettings {
    std::string adapter{kLoopbackAdapter};
    std::uint32_t baud{500000};
};

struct SignalSetting {
    std::string name;
    double value{};
};

struct MessageSetting {
    std::uint32_t id{};
    bool extended{};
    std::string name;
    bool decode{true};
    bool simulate{false};
    std::chrono::milliseconds cycle_time{250};
    std::vector<SignalSetting> signals;
};

// Application-owned, per-DBC settings. The DBC itself is never modified.
struct DbcConfig {
    static constexpr int kVersion = 1;
    std::string dbc_path;
    std::string dbc_hash;
    ConnectionSettings connection;
    std::vector<MessageSetting> messages;
};

struct RestoredConfig {
    ConnectionSettings connection;
    // Aligned with Database::messages(); empty when the config has no usable entry.
    std::vector<std::optional<MessageSetting>> messages;
    std::vector<std::string> warnings;
};

std::string hash_file(const std::filesystem::path& path);
// CAN_DUDE_CONFIG_DIR overrides the platform default (%APPDATA%, XDG_CONFIG_HOME, ~/.config).
std::filesystem::path config_path_for(const std::filesystem::path& dbc_path);
std::string serialize_config(const DbcConfig& config);
DbcConfig parse_config(const std::string& text);
// Returns nullopt when no config exists; throws on unreadable or malformed files.
std::optional<DbcConfig> load_config(const std::filesystem::path& path);
// Writes to a temporary file, then replaces the target.
void save_config(const std::filesystem::path& path, const DbcConfig& config);

DbcConfig capture_config(const std::filesystem::path& dbc_path, const std::string& dbc_hash,
                         const Database& database, const ConnectionSettings& connection,
                         const std::vector<MessageState>& states);
// Matches by CAN ID and format. A different name or a changed DBC hash yields a warning.
RestoredConfig reconcile(const Database& database, const std::string& dbc_hash,
                         const DbcConfig& config);

}
