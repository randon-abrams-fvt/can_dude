#include "can_dude/config.hpp"

#include <algorithm>
#include <cerrno>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <iterator>
#include <sstream>
#include <stdexcept>
#include <system_error>

namespace can_dude {
namespace {

constexpr std::uint64_t kFnvBasis = 1469598103934665603ull;

std::string hex64(std::uint64_t value) {
    char text[17];
    std::snprintf(text, sizeof text, "%016llx", static_cast<unsigned long long>(value));
    return text;
}

std::uint64_t fnv1a(const char* data, std::size_t size, std::uint64_t hash = kFnvBasis) {
    for (std::size_t i = 0; i < size; ++i) {
        hash = (hash ^ static_cast<unsigned char>(data[i])) * 1099511628211ull;
    }
    return hash;
}

std::string utf8(const std::filesystem::path& path) {
    const auto text = path.u8string();
    return std::string(text.begin(), text.end());
}

std::optional<std::filesystem::path> env_path(const char* name) {
    const char* value = std::getenv(name);
    if (value && *value) {
        return std::filesystem::path(value);
    }
    return std::nullopt;
}

std::filesystem::path config_root() {
    if (const auto dir = env_path("CAN_DUDE_CONFIG_DIR")) {
        return *dir;
    }
#ifdef _WIN32
    if (const auto dir = env_path("APPDATA")) {
        return *dir / "can_dude";
    }
#endif
    if (const auto dir = env_path("XDG_CONFIG_HOME")) {
        return *dir / "can_dude";
    }
    if (const auto dir = env_path("HOME")) {
        return *dir / ".config" / "can_dude";
    }
    throw std::runtime_error("Cannot locate a configuration directory");
}

const char* format_name(bool extended) { return extended ? "EXT" : "STD"; }

bool parse_format(const std::string& text) {
    if (text != "STD" && text != "EXT") {
        throw std::runtime_error("Config has an invalid ID format: " + text);
    }
    return text == "EXT";
}

std::uint64_t parse_unsigned(const std::string& text, int base, const char* what) {
    errno = 0;
    char* end{};
    const auto value = std::strtoull(text.c_str(), &end, base);
    if (text.empty() || text[0] == '-' || *end != '\0' || errno != 0) {
        throw std::runtime_error(std::string("Config has an invalid ") + what + ": " + text);
    }
    return value;
}

double parse_double(const std::string& text) {
    char* end{};
    const double value = std::strtod(text.c_str(), &end);
    if (text.empty() || *end != '\0') {
        throw std::runtime_error("Config has an invalid signal value: " + text);
    }
    return value;
}

std::string rest(std::istringstream& line) {
    std::string text;
    std::getline(line, text);
    const auto start = text.find_first_not_of(' ');
    return start == std::string::npos ? std::string() : text.substr(start);
}

MessageSetting* find_message(DbcConfig& config, std::uint32_t id, bool extended) {
    for (auto& message : config.messages) {
        if (message.id == id && message.extended == extended) {
            return &message;
        }
    }
    return nullptr;
}

}

const std::vector<AdapterInfo>& adapters() {
    static const std::vector<AdapterInfo> list = [] {
        std::vector<AdapterInfo> result{{kLoopbackAdapter, "Loopback (simulated)", true}};
        for (int channel = 1; channel <= 8; ++channel) {
            const auto number = std::to_string(channel);
            result.push_back({"PCAN_USBBUS" + number, "PCAN-USB " + number, false});
        }
        return result;
    }();
    return list;
}

const std::vector<std::uint32_t>& baud_rates() {
    static const std::vector<std::uint32_t> list{
        50000, 100000, 125000, 250000, 500000, 800000, 1000000};
    return list;
}

std::string hash_file(const std::filesystem::path& path) {
    std::ifstream file(path, std::ios::binary);
    if (!file) {
        throw std::runtime_error("Cannot read " + utf8(path));
    }
    std::uint64_t hash = kFnvBasis;
    char buffer[8192];
    while (file.read(buffer, sizeof buffer) || file.gcount() > 0) {
        hash = fnv1a(buffer, static_cast<std::size_t>(file.gcount()), hash);
    }
    if (file.bad()) {
        throw std::runtime_error("Cannot finish reading " + utf8(path));
    }
    return hex64(hash);
}

std::filesystem::path config_path_for(const std::filesystem::path& dbc_path) {
    std::error_code ec;
    auto absolute = std::filesystem::weakly_canonical(dbc_path, ec);
    if (ec) {
        absolute = std::filesystem::absolute(dbc_path);
    }
    const auto key = utf8(absolute);
    const auto stem = utf8(absolute.stem());
    return config_root() / "configs" / (stem + "-" + hex64(fnv1a(key.data(), key.size())) + ".cfg");
}

std::string serialize_config(const DbcConfig& config) {
    std::ostringstream out;
    out << "can_dude_config " << DbcConfig::kVersion << '\n';
    out << "dbc_path " << config.dbc_path << '\n';
    out << "dbc_hash " << config.dbc_hash << '\n';
    out << "adapter " << config.connection.adapter << '\n';
    out << "baud " << config.connection.baud << '\n';
    char id[16], value[64];
    for (const auto& message : config.messages) {
        std::snprintf(id, sizeof id, "%X", message.id);
        out << "message " << id << ' ' << format_name(message.extended) << ' ' << message.decode
            << ' ' << message.simulate << ' ' << message.cycle_time.count() << ' ' << message.name
            << '\n';
        for (const auto& signal : message.signals) {
            std::snprintf(value, sizeof value, "%.17g", signal.value);
            out << "signal " << id << ' ' << format_name(message.extended) << ' ' << value << ' '
                << signal.name << '\n';
        }
    }
    return out.str();
}

DbcConfig parse_config(const std::string& text) {
    std::istringstream in(text);
    std::string header;
    std::getline(in, header);
    if (header.rfind("can_dude_config ", 0) != 0) {
        throw std::runtime_error("Not a CAN Dude configuration file");
    }
    const auto version = parse_unsigned(header.substr(16), 10, "version");
    if (version != DbcConfig::kVersion) {
        throw std::runtime_error("Unsupported configuration version " + std::to_string(version));
    }
    DbcConfig config;
    bool has_adapter = false, has_baud = false;
    std::string text_line;
    while (std::getline(in, text_line)) {
        if (text_line.empty()) {
            continue;
        }
        std::istringstream line(text_line);
        std::string key;
        line >> key;
        if (key == "dbc_path") {
            config.dbc_path = rest(line);
        } else if (key == "dbc_hash") {
            line >> config.dbc_hash;
        } else if (key == "adapter") {
            line >> config.connection.adapter;
            has_adapter = !config.connection.adapter.empty();
        } else if (key == "baud") {
            std::string baud;
            line >> baud;
            config.connection.baud = static_cast<std::uint32_t>(parse_unsigned(baud, 10, "baud rate"));
            has_baud = config.connection.baud > 0;
        } else if (key == "message") {
            std::string id, format, decode, simulate, cycle;
            line >> id >> format >> decode >> simulate >> cycle;
            MessageSetting message;
            message.id = static_cast<std::uint32_t>(parse_unsigned(id, 16, "CAN ID"));
            message.extended = parse_format(format);
            message.decode = parse_unsigned(decode, 10, "decode flag") != 0;
            message.simulate = parse_unsigned(simulate, 10, "simulate flag") != 0;
            message.cycle_time = std::chrono::milliseconds{
                static_cast<std::int64_t>(parse_unsigned(cycle, 10, "cycle time"))};
            message.name = rest(line);
            if (find_message(config, message.id, message.extended)) {
                throw std::runtime_error("Config repeats message " + message.name);
            }
            config.messages.push_back(std::move(message));
        } else if (key == "signal") {
            std::string id, format, value;
            line >> id >> format >> value;
            auto* message = find_message(
                config, static_cast<std::uint32_t>(parse_unsigned(id, 16, "CAN ID")),
                parse_format(format));
            if (!message) {
                throw std::runtime_error("Config has a signal without its message");
            }
            message->signals.push_back({rest(line), parse_double(value)});
        } else {
            throw std::runtime_error("Config has an unknown entry: " + key);
        }
    }
    if (!has_adapter || !has_baud) {
        throw std::runtime_error("Config is missing the adapter or baud rate");
    }
    return config;
}

std::optional<DbcConfig> load_config(const std::filesystem::path& path) {
    std::error_code ec;
    const bool exists = std::filesystem::exists(path, ec);
    if (ec) {
        throw std::runtime_error("Cannot access " + utf8(path) + ": " + ec.message());
    }
    if (!exists) {
        return std::nullopt;
    }
    std::ifstream file(path, std::ios::binary);
    if (!file) {
        throw std::runtime_error("Cannot read " + utf8(path));
    }
    std::string text((std::istreambuf_iterator<char>(file)), std::istreambuf_iterator<char>());
    if (file.bad()) {
        throw std::runtime_error("Cannot finish reading " + utf8(path));
    }
    return parse_config(text);
}

void save_config(const std::filesystem::path& path, const DbcConfig& config) {
    std::error_code ec;
    std::filesystem::create_directories(path.parent_path(), ec);
    if (ec) {
        throw std::runtime_error("Cannot create " + utf8(path.parent_path()) + ": " + ec.message());
    }
    auto temporary = path;
    temporary += ".tmp";
    {
        std::ofstream file(temporary, std::ios::binary | std::ios::trunc);
        file << serialize_config(config);
        file.flush();
        if (!file) {
            throw std::runtime_error("Cannot write " + utf8(temporary));
        }
    }
    std::filesystem::rename(temporary, path, ec);
    if (ec) {
        std::filesystem::remove(temporary, ec);
        throw std::runtime_error("Cannot replace " + utf8(path));
    }
}

DbcConfig capture_config(const std::filesystem::path& dbc_path, const std::string& dbc_hash,
                         const Database& database, const ConnectionSettings& connection,
                         const std::vector<MessageState>& states) {
    DbcConfig config;
    config.dbc_path = utf8(dbc_path);
    config.dbc_hash = dbc_hash;
    config.connection = connection;
    const auto& messages = database.messages();
    for (std::size_t i = 0; i < messages.size() && i < states.size(); ++i) {
        MessageSetting setting;
        setting.id = messages[i].id;
        setting.extended = messages[i].extended;
        setting.name = messages[i].name;
        setting.decode = states[i].decode;
        setting.simulate = states[i].simulate;
        setting.cycle_time = states[i].cycle_time;
        for (std::size_t s = 0; s < messages[i].signals.size() && s < states[i].values.size(); ++s) {
            setting.signals.push_back({messages[i].signals[s].name, states[i].values[s]});
        }
        config.messages.push_back(std::move(setting));
    }
    return config;
}

RestoredConfig reconcile(const Database& database, const std::string& dbc_hash,
                         const DbcConfig& config) {
    RestoredConfig result;
    result.connection = config.connection;
    const auto& messages = database.messages();
    result.messages.resize(messages.size());
    if (config.dbc_hash != dbc_hash) {
        result.warnings.push_back(
            "The DBC changed since this configuration was saved; review the restored settings.");
    }
    std::size_t matched = 0;
    for (const auto& saved : config.messages) {
        const auto found = std::find_if(messages.begin(), messages.end(), [&](const Message& message) {
            return message.id == saved.id && message.extended == saved.extended;
        });
        if (found == messages.end()) {
            result.warnings.push_back("Saved message " + saved.name + " is no longer in the DBC.");
            continue;
        }
        if (found->name != saved.name) {
            result.warnings.push_back("Skipped " + saved.name + ": that CAN ID is now " +
                                      found->name + ".");
            continue;
        }
        result.messages[static_cast<std::size_t>(found - messages.begin())] = saved;
        ++matched;
    }
    if (matched < messages.size() && !config.messages.empty()) {
        result.warnings.push_back(std::to_string(messages.size() - matched) +
                                  " DBC message(s) had no saved settings and use defaults.");
    }
    return result;
}

}
