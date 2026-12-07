#include "app.hpp"

#include <imgui.h>
#include <implot.h>

#include <algorithm>
#include <stdexcept>
#include <utility>

namespace can_dude {

void initial_window(float x, float y, float width, float height, ImGuiCond layout) {
    const auto* viewport = ImGui::GetMainViewport();
    ImGui::SetNextWindowPos(
        ImVec2(viewport->WorkPos.x + x * viewport->WorkSize.x,
               viewport->WorkPos.y + y * viewport->WorkSize.y), layout);
    ImGui::SetNextWindowSize(
        ImVec2(width * viewport->WorkSize.x, height * viewport->WorkSize.y), layout);
}

App::App(FilePicker picker) : picker_(std::move(picker)) {
    if (!picker_) {
        throw std::invalid_argument("A DBC file picker is required");
    }
}

void App::open(const std::filesystem::path& path) {
    auto database = Database::load(path);
    const auto hash = hash_file(path);
    const auto config_file = config_path_for(path);
    std::optional<DbcConfig> saved;
    std::string config_error;
    try {
        saved = load_config(config_file);
    } catch (const std::exception& error) {
        config_error = std::string("Could not load the saved configuration: ") + error.what();
    }
    engine_.load(database);
    relayout_ = relayout_ || !database_;
    database_ = std::move(database);
    loaded_path_ = path;
    config_file_ = config_file;
    dbc_hash_ = hash;
    selected_ = 0;
    plotted_name_.clear();
    error_.clear();
    warnings_.clear();
    config_saved_ = saved.has_value();
    if (saved) {
        restore(reconcile(*database_, dbc_hash_, *saved));
    }
    if (!config_error.empty()) {
        warnings_.push_back(config_error);
    }
    saved_text_ = current_config_text(engine_.snapshot());
}

void App::restore(const RestoredConfig& restored) {
    warnings_ = restored.warnings;
    // An open connection keeps its adapter and baud; the saved ones apply after disconnecting.
    if (!engine_.snapshot().connected) {
        pending_ = restored.connection;
    } else if (restored.connection.adapter != pending_.adapter ||
               restored.connection.baud != pending_.baud) {
        warnings_.push_back("The saved adapter settings were not applied while connected.");
    }
    const auto& messages = database_->messages();
    for (std::size_t i = 0; i < restored.messages.size(); ++i) {
        const auto& saved = restored.messages[i];
        if (!saved) {
            continue;
        }
        const auto& name = messages[i].name;
        engine_.set_decode(i, saved->decode);
        try {
            engine_.set_cycle_time(i, saved->cycle_time);
        } catch (const std::exception& error) {
            warnings_.push_back(name + ": " + error.what());
        }
        for (const auto& value : saved->signals) {
            const auto& signals = messages[i].signals;
            const auto found = std::find_if(signals.begin(), signals.end(),
                                            [&](const Signal& signal) { return signal.name == value.name; });
            if (found != signals.end()) {
                engine_.set_value(i, static_cast<std::size_t>(found - signals.begin()), value.value);
            }
        }
        if (saved->simulate) {
            try {
                engine_.set_simulate(i, true);
            } catch (const std::exception& error) {
                warnings_.push_back(name + " was not enabled for simulation: " + error.what());
            }
        }
    }
}

void App::browse() {
    try {
        if (const auto path = picker_()) {
            open(*path);
        }
    } catch (const std::exception& error) {
        error_ = error.what();
    }
}

void App::guarded(const std::function<void()>& action) {
    try {
        action();
        error_.clear();
    } catch (const std::exception& error) {
        error_ = error.what();
    }
}

void App::connect() { guarded([&] { engine_.connect(pending_); }); }
void App::disconnect() { guarded([&] { engine_.disconnect(); }); }
void App::start() { guarded([&] { engine_.start(); }); }
void App::stop() { guarded([&] { engine_.stop(); }); }

std::string App::current_config_text(const Snapshot& snapshot) const {
    return serialize_config(
        capture_config(loaded_path_, dbc_hash_, *database_, pending_, snapshot.states));
}

void App::save() {
    if (!database_) {
        error_ = "Load a DBC first";
        return;
    }
    try {
        const auto snapshot = engine_.snapshot();
        save_config(config_file_,
                    capture_config(loaded_path_, dbc_hash_, *database_, pending_, snapshot.states));
        saved_text_ = current_config_text(snapshot);
        config_saved_ = true;
        warnings_.clear();
        error_.clear();
    } catch (const std::exception& error) {
        error_ = std::string("Could not save the configuration: ") + error.what();
    }
}

const std::filesystem::path& App::loaded_path() const noexcept { return loaded_path_; }
const std::filesystem::path& App::config_file() const noexcept { return config_file_; }
const std::string& App::error() const noexcept { return error_; }
const std::vector<std::string>& App::warnings() const noexcept { return warnings_; }
ConnectionSettings& App::connection_settings() noexcept { return pending_; }
Snapshot App::snapshot() const { return engine_.snapshot(); }

bool App::unsaved() const {
    return database_ && current_config_text(engine_.snapshot()) != saved_text_;
}

void App::render() {
    ImGui::DockSpaceOverViewport(0, ImGui::GetMainViewport());
    const auto snapshot = engine_.snapshot();
    const auto layout = relayout_ ? ImGuiCond_Always : ImGuiCond_FirstUseEver;
    config_panel(snapshot, layout);
    if (database_) {
        signals(snapshot, layout);
    }
    trace(snapshot, layout);
    if (database_) {
        plot(snapshot, layout);
    }
    relayout_ = false;
}

void App::signals(const Snapshot& snapshot, ImGuiCond layout) {
    initial_window(0.42f, 0, 0.58f, 0.34f, layout);
    ImGui::Begin("Signals and simulation");
    const auto& message = database_->messages()[selected_];
    const auto& state = snapshot.states[selected_];
    ImGui::TextUnformatted(message.name.c_str());
    if (!message.unsupported_reason.empty()) {
        ImGui::TextWrapped("Unsupported: %s", message.unsupported_reason.c_str());
    }
    if (!state.error.empty()) {
        ImGui::TextWrapped("Simulation error: %s", state.error.c_str());
    }
    ImGui::TextWrapped("Physical value edits apply immediately. Invalid values block that message.");
    if (ImGui::BeginTable("signals", 4, ImGuiTableFlags_Borders | ImGuiTableFlags_ScrollY)) {
        ImGui::TableSetupColumn("Signal");
        ImGui::TableSetupColumn("Simulated value");
        ImGui::TableSetupColumn("Decoded value");
        ImGui::TableSetupColumn("Plot");
        ImGui::TableHeadersRow();
        for (std::size_t i = 0; i < message.signals.size(); ++i) {
            ImGui::PushID(static_cast<int>(i));
            ImGui::TableNextRow();
            ImGui::TableNextColumn();
            ImGui::Text("%s [%s]", message.signals[i].name.c_str(), message.signals[i].unit.c_str());
            ImGui::TableNextColumn();
            double value = state.values[i];
            ImGui::SetNextItemWidth(-1);
            if (ImGui::InputDouble("##value", &value, 0, 0, "%.9g")) {
                engine_.set_value(selected_, i, value);
            }
            ImGui::TableNextColumn();
            for (const auto& sample : state.latest) {
                if (sample.signal == i) {
                    ImGui::Text("%.9g", sample.value);
                }
            }
            ImGui::TableNextColumn();
            if (ImGui::SmallButton("Plot")) {
                engine_.select_plot(selected_, i);
                plotted_name_ = message.name + "." + message.signals[i].name;
            }
            ImGui::PopID();
        }
        ImGui::EndTable();
    }
    ImGui::End();
}

void App::trace(const Snapshot& snapshot, ImGuiCond layout) {
    if (database_) {
        initial_window(0.42f, 0.34f, 0.58f, 0.33f, layout);
    } else {
        initial_window(0.42f, 0, 0.58f, 1.0f, layout);
    }
    ImGui::Begin("Live trace");
    ImGui::Text("Recent 1024 entries; %zu older entries removed", snapshot.removed_trace_entries);
    if (ImGui::BeginTable("trace", 5,
                         ImGuiTableFlags_Borders | ImGuiTableFlags_RowBg | ImGuiTableFlags_ScrollY)) {
        ImGui::TableSetupColumn("Time (s)");
        ImGui::TableSetupColumn("Direction");
        ImGui::TableSetupColumn("CAN ID");
        ImGui::TableSetupColumn("Length");
        ImGui::TableSetupColumn("Data");
        ImGui::TableHeadersRow();
        ImGuiListClipper clipper;
        clipper.Begin(static_cast<int>(snapshot.trace.size()));
        while (clipper.Step()) {
            for (int i = clipper.DisplayStart; i < clipper.DisplayEnd; ++i) {
                const auto& record = snapshot.trace[static_cast<std::size_t>(i)];
                ImGui::TableNextRow();
                ImGui::TableNextColumn();
                ImGui::Text("%.6f", record.seconds);
                ImGui::TableNextColumn();
                ImGui::TextUnformatted(record.transmit ? "TX" : "RX (echo)");
                ImGui::TableNextColumn();
                ImGui::Text("%08X %s", record.frame.id, record.frame.extended ? "EXT" : "STD");
                ImGui::TableNextColumn();
                ImGui::Text("%u", static_cast<unsigned>(record.frame.size));
                ImGui::TableNextColumn();
                for (std::uint8_t b = 0; b < record.frame.size; ++b) {
                    if (b) {
                        ImGui::SameLine();
                    }
                    ImGui::Text("%02X", static_cast<unsigned>(record.frame.data[b]));
                }
            }
        }
        ImGui::EndTable();
    }
    ImGui::End();
}

void App::plot(const Snapshot& snapshot, ImGuiCond layout) {
    initial_window(0.42f, 0.67f, 0.58f, 0.33f, layout);
    ImGui::Begin("Signal plot");
    ImGui::Text("Recent 2048 points; %zu older points removed", snapshot.removed_plot_points);
    if (plotted_name_.empty()) {
        ImGui::TextUnformatted("Choose a signal with Plot, then connect, enable simulation and press Start.");
    } else {
        plot_times_.clear();
        plot_values_.clear();
        for (const auto& point : snapshot.plot) {
            plot_times_.push_back(point.seconds);
            plot_values_.push_back(point.value);
        }
        if (ImPlot::BeginPlot(plotted_name_.c_str(), ImVec2(-1, -1))) {
            ImPlot::SetupAxes("Elapsed monotonic time (s)", "Physical value");
            if (!plot_times_.empty()) {
                ImPlot::PlotLine(plotted_name_.c_str(), plot_times_.data(),
                                 plot_values_.data(), static_cast<int>(plot_times_.size()));
            }
            ImPlot::EndPlot();
        }
    }
    ImGui::End();
}

}
