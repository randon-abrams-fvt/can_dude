#pragma once

#include "can_dude/config.hpp"
#include "can_dude/engine.hpp"

#include <imgui.h>

#include <functional>
#include <optional>

namespace can_dude {

// Fractions of the work area; layout is ImGuiCond_FirstUseEver or ImGuiCond_Always.
void initial_window(float x, float y, float width, float height, ImGuiCond layout);

class App {
public:
    using FilePicker = std::function<std::optional<std::filesystem::path>()>;
    explicit App(FilePicker picker);
    void open(const std::filesystem::path& path);
    void browse();
    // Connection and run controls report failures through error().
    void connect();
    void disconnect();
    void start();
    void stop();
    // Writes the current settings to this DBC's configuration file.
    void save();
    const std::filesystem::path& loaded_path() const noexcept;
    const std::filesystem::path& config_file() const noexcept;
    const std::string& error() const noexcept;
    const std::vector<std::string>& warnings() const noexcept;
    ConnectionSettings& connection_settings() noexcept;
    bool unsaved() const;
    Snapshot snapshot() const;
    void render();

private:
    void guarded(const std::function<void()>& action);
    void restore(const RestoredConfig& restored);
    std::string current_config_text(const Snapshot& snapshot) const;
    void config_panel(const Snapshot& snapshot, ImGuiCond layout);
    void connection_controls(const Snapshot& snapshot);
    void message_table(const Snapshot& snapshot);
    void signals(const Snapshot& snapshot, ImGuiCond layout);
    void trace(const Snapshot& snapshot, ImGuiCond layout);
    void plot(const Snapshot& snapshot, ImGuiCond layout);
    FilePicker picker_;
    std::filesystem::path loaded_path_;
    std::shared_ptr<const Database> database_;
    Engine engine_;
    std::filesystem::path config_file_;
    std::string dbc_hash_;
    std::string saved_text_;
    bool config_saved_{};
    bool relayout_{};
    ConnectionSettings pending_;
    std::vector<std::string> warnings_;
    std::size_t selected_{};
    std::string error_;
    std::string plotted_name_;
    std::vector<double> plot_times_;
    std::vector<double> plot_values_;
};

}
