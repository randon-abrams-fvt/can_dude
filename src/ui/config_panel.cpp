#include "app.hpp"

#include <imgui.h>

#include <stdexcept>
#include <string>

namespace can_dude {
namespace {

constexpr ImVec4 kGood{0.35f, 0.85f, 0.45f, 1.0f};
constexpr ImVec4 kWarn{0.95f, 0.75f, 0.25f, 1.0f};
constexpr ImVec4 kBad{0.95f, 0.40f, 0.40f, 1.0f};
constexpr ImVec4 kMuted{0.62f, 0.62f, 0.62f, 1.0f};

std::string baud_label(std::uint32_t baud) {
    return baud % 1000 == 0 ? std::to_string(baud / 1000) + " kbit/s"
                            : std::to_string(baud) + " bit/s";
}

}

void App::config_panel(const Snapshot& snapshot, ImGuiCond layout) {
    initial_window(0, 0, 0.42f, 1.0f, layout);
    ImGui::Begin("Config");
    ImGui::TextUnformatted("DBC file");
    if (ImGui::Button("Open DBC...")) {
        browse();
    }
    ImGui::SameLine();
    if (loaded_path_.empty()) {
        ImGui::TextColored(kMuted, "Select a DBC file to decode and simulate messages.");
    } else {
        const auto utf8 = loaded_path_.u8string();
        const std::string display(utf8.begin(), utf8.end());
        ImGui::TextWrapped("%s", display.c_str());
    }
    if (!error_.empty()) {
        ImGui::TextColored(kBad, "Error: %s", error_.c_str());
    }
    if (!snapshot.error.empty()) {
        ImGui::TextColored(kBad, "Adapter error: %s", snapshot.error.c_str());
    }
    for (const auto& warning : warnings_) {
        ImGui::TextColored(kWarn, "Warning: %s", warning.c_str());
    }

    ImGui::SeparatorText("Adapter");
    connection_controls(snapshot);

    if (!database_) {
        ImGui::TextColored(kMuted, "No DBC: the trace shows raw frames only.");
        ImGui::End();
        return;
    }
    ImGui::SeparatorText("Configuration");
    if (ImGui::Button("Save configuration")) {
        save();
    }
    ImGui::SameLine();
    if (unsaved()) {
        ImGui::TextColored(kWarn, config_saved_ ? "Unsaved changes" : "Not saved yet");
    } else {
        ImGui::TextColored(kGood, "Saved");
    }
    const auto utf8 = config_file_.u8string();
    ImGui::TextColored(kMuted, "%s", std::string(utf8.begin(), utf8.end()).c_str());

    ImGui::SeparatorText("Messages");
    message_table(snapshot);
    ImGui::End();
}

void App::connection_controls(const Snapshot& snapshot) {
    ImGui::BeginDisabled(snapshot.connected);
    const auto& known = adapters();
    std::string current = pending_.adapter;
    for (const auto& adapter : known) {
        if (adapter.id == pending_.adapter) {
            current = adapter.label;
        }
    }
    ImGui::SetNextItemWidth(220);
    if (ImGui::BeginCombo("CAN adapter", current.c_str())) {
        for (const auto& adapter : known) {
            if (ImGui::Selectable(adapter.label.c_str(), adapter.id == pending_.adapter)) {
                pending_.adapter = adapter.id;
            }
        }
        ImGui::EndCombo();
    }
    ImGui::SetNextItemWidth(220);
    if (ImGui::BeginCombo("Baud rate", baud_label(pending_.baud).c_str())) {
        for (const auto baud : baud_rates()) {
            if (ImGui::Selectable(baud_label(baud).c_str(), baud == pending_.baud)) {
                pending_.baud = baud;
            }
        }
        ImGui::EndCombo();
    }
    ImGui::EndDisabled();

    if (ImGui::Button(snapshot.connected ? "Disconnect" : "Connect", ImVec2(110, 0))) {
        snapshot.connected ? disconnect() : connect();
    }
    ImGui::SameLine();
    ImGui::BeginDisabled(!snapshot.connected);
    if (ImGui::Button(snapshot.running ? "Stop" : "Start", ImVec2(110, 0))) {
        snapshot.running ? stop() : start();
    }
    ImGui::EndDisabled();
    ImGui::SameLine();
    if (!snapshot.connected) {
        ImGui::TextColored(kMuted, "Disconnected");
    } else if (!snapshot.running) {
        ImGui::TextColored(kWarn, "Connected, stopped");
    } else {
        ImGui::TextColored(kGood, "Running");
    }
    if (database_) {
        std::size_t simulated = 0;
        for (const auto& state : snapshot.states) {
            simulated += state.simulate ? 1 : 0;
        }
        if (snapshot.running) {
            ImGui::Text("%zu simulated message(s) transmitting at %s.", simulated,
                        baud_label(snapshot.connection.baud).c_str());
        } else {
            ImGui::TextColored(kMuted, "%zu message(s) will transmit once connected and started.",
                               simulated);
        }
    }
    if (pending_.adapter == kLoopbackAdapter) {
        ImGui::TextColored(kMuted, "Loopback only: no hardware is opened and the baud rate has no effect.");
    }
}

void App::message_table(const Snapshot& snapshot) {
    static ImGuiTextFilter filter;
    filter.Draw("Search");
    const auto& messages = database_->messages();
    ImGui::SameLine();
    const auto bulk = [&](const char* label, auto&& apply) {
        if (ImGui::SmallButton(label)) {
            for (std::size_t i = 0; i < messages.size(); ++i) {
                if (filter.PassFilter(messages[i].name.c_str())) {
                    apply(i);
                }
            }
        }
    };
    bulk("Decode all", [&](std::size_t i) { engine_.set_decode(i, true); });
    ImGui::SameLine();
    bulk("Decode none", [&](std::size_t i) { engine_.set_decode(i, false); });
    ImGui::SameLine();
    bulk("Simulate none", [&](std::size_t i) { engine_.set_simulate(i, false); });
    if (ImGui::BeginTable("messages", 5,
                          ImGuiTableFlags_Borders | ImGuiTableFlags_RowBg | ImGuiTableFlags_ScrollY |
                              ImGuiTableFlags_Resizable)) {
        ImGui::TableSetupScrollFreeze(0, 1);
        ImGui::TableSetupColumn("Decode", ImGuiTableColumnFlags_WidthFixed);
        ImGui::TableSetupColumn("Simulate", ImGuiTableColumnFlags_WidthFixed);
        ImGui::TableSetupColumn("CAN ID", ImGuiTableColumnFlags_WidthFixed);
        ImGui::TableSetupColumn("Message", ImGuiTableColumnFlags_WidthStretch);
        ImGui::TableSetupColumn("Cycle (ms)", ImGuiTableColumnFlags_WidthFixed);
        ImGui::TableHeadersRow();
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
                guarded([&] { engine_.set_simulate(i, simulate); });
                if (!error_.empty()) {
                    error_ = message.name + ": " + error_;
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
                guarded([&] { engine_.set_cycle_time(i, std::chrono::milliseconds{interval}); });
            }
            ImGui::PopID();
        }
        ImGui::EndTable();
    }
}

}
