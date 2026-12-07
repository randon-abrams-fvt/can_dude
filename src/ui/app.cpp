#include "app.hpp"

#include <imgui.h>
#include <implot.h>

#include <stdexcept>
#include <utility>

namespace can_dude {
namespace {

void initial_window(float x, float y, float width, float height) {
    const auto* viewport = ImGui::GetMainViewport();
    ImGui::SetNextWindowPos(
        ImVec2(viewport->WorkPos.x + x * viewport->WorkSize.x,
               viewport->WorkPos.y + y * viewport->WorkSize.y), ImGuiCond_FirstUseEver);
    ImGui::SetNextWindowSize(
        ImVec2(width * viewport->WorkSize.x, height * viewport->WorkSize.y),
        ImGuiCond_FirstUseEver);
}

}

App::App(FilePicker picker) : picker_(std::move(picker)) {
    if (!picker_) {
        throw std::invalid_argument("A DBC file picker is required");
    }
}

void App::open(const std::filesystem::path& path) {
    auto database = Database::load(path);
    engine_.load(database);
    database_ = std::move(database);
    loaded_path_ = path;
    selected_ = 0;
    plotted_name_.clear();
    error_.clear();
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

const std::filesystem::path& App::loaded_path() const noexcept { return loaded_path_; }
const std::string& App::error() const noexcept { return error_; }

void App::render() {
    ImGui::DockSpaceOverViewport(0, ImGui::GetMainViewport());
    auto snapshot = engine_.snapshot();
    initial_window(0, 0, 1, 0.22f);
    ImGui::Begin("Workspace");
    ImGui::TextUnformatted("CAN Dude - offline foundation");
    ImGui::TextWrapped("Loopback only. No PCAN hardware is opened. Selections are not saved yet.");
    if (ImGui::Button("Open DBC...")) {
        browse();
        snapshot = engine_.snapshot();
    }
    ImGui::SameLine();
    ImGui::BeginDisabled(!database_);
    if (ImGui::Button(snapshot.connected ? "Disconnect loopback" : "Connect loopback")) {
        engine_.connect_loopback(!snapshot.connected);
    }
    ImGui::EndDisabled();
    if (loaded_path_.empty()) {
        ImGui::TextUnformatted("No DBC loaded.");
    } else {
        const auto utf8 = loaded_path_.u8string();
        const std::string display(utf8.begin(), utf8.end());
        ImGui::TextWrapped("DBC: %s", display.c_str());
    }
    ImGui::TextUnformatted(snapshot.connected ? "LOOPBACK CONNECTED" : "DISCONNECTED");
    ImGui::TextWrapped("Enabled messages transmit automatically in loopback when connected.");
    if (!error_.empty()) {
        ImGui::TextWrapped("Error: %s", error_.c_str());
    }
    ImGui::End();
    if (!database_) {
        return;
    }
    messages(snapshot);
    signals(snapshot);
    trace(snapshot);
    plot(snapshot);
}

void App::messages(const Snapshot& snapshot) {
    initial_window(0, 0.22f, 0.55f, 0.38f);
    ImGui::Begin("Messages");
    static ImGuiTextFilter filter;
    filter.Draw("Search");
    if (ImGui::BeginTable("messages", 5,
                         ImGuiTableFlags_Borders | ImGuiTableFlags_RowBg | ImGuiTableFlags_ScrollY)) {
        ImGui::TableSetupColumn("Decode");
        ImGui::TableSetupColumn("Simulate");
        ImGui::TableSetupColumn("CAN ID");
        ImGui::TableSetupColumn("Message");
        ImGui::TableSetupColumn("Cycle (ms)");
        ImGui::TableHeadersRow();
        const auto& messages = database_->messages();
        for (std::size_t i = 0; i < messages.size(); ++i) {
            const auto& message = messages[i];
            if (!filter.PassFilter(message.name.c_str())) {
                continue;
            }
            ImGui::PushID(static_cast<int>(i));
            ImGui::TableNextRow();
            ImGui::TableNextColumn();
            bool decode = snapshot.states[i].decode;
            if (ImGui::Checkbox("##decode", &decode)) {
                engine_.set_decode(i, decode);
            }
            ImGui::TableNextColumn();
            bool simulate = snapshot.states[i].simulate;
            ImGui::BeginDisabled(!message.unsupported_reason.empty());
            if (ImGui::Checkbox("##simulate", &simulate)) {
                try {
                    engine_.set_simulate(i, simulate);
                    error_.clear();
                } catch (const std::runtime_error& error) {
                    error_ = message.name + ": " + error.what();
                }
            }
            ImGui::EndDisabled();
            ImGui::TableNextColumn();
            ImGui::Text("%08X %s", message.id, message.extended ? "EXT" : "STD");
            ImGui::TableNextColumn();
            if (ImGui::Selectable(message.name.c_str(), selected_ == i)) {
                selected_ = i;
            }
            ImGui::TableNextColumn();
            int interval = static_cast<int>(snapshot.states[i].cycle_time.count());
            ImGui::SetNextItemWidth(100);
            if (ImGui::InputInt("##cycle", &interval, 0, 0)) {
                try {
                    engine_.set_cycle_time(i, std::chrono::milliseconds{interval});
                    error_.clear();
                } catch (const std::invalid_argument& error) {
                    error_ = error.what();
                }
            }
            ImGui::PopID();
        }
        ImGui::EndTable();
    }
    ImGui::End();
}

void App::signals(const Snapshot& snapshot) {
    initial_window(0.55f, 0.22f, 0.45f, 0.38f);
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

void App::trace(const Snapshot& snapshot) {
    initial_window(0, 0.60f, 0.55f, 0.40f);
    ImGui::Begin("Live trace (loopback)");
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

void App::plot(const Snapshot& snapshot) {
    initial_window(0.55f, 0.60f, 0.45f, 0.40f);
    ImGui::Begin("Signal plot");
    ImGui::Text("Recent 2048 points; %zu older points removed", snapshot.removed_plot_points);
    if (plotted_name_.empty()) {
        ImGui::TextUnformatted("Choose a signal with Plot, then enable simulation and connect loopback.");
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
