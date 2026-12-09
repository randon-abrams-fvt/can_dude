#include "app.hpp"
#include "font.hpp"

#include <imgui.h>
#include <implot.h>

#include <fstream>
#include <iostream>
#include <iterator>
#include <stdexcept>
#include <thread>

#ifdef _WIN32
#include <stdlib.h>
#endif

namespace {

void check(bool condition, const char* message) {
    if (!condition) {
        throw std::runtime_error(message);
    }
}

}

int main() {
    const auto config_dir = std::filesystem::temp_directory_path() / "can_dude_ui_test_config";
    std::filesystem::remove_all(config_dir);
#ifdef _WIN32
    _putenv_s("CAN_DUDE_CONFIG_DIR", config_dir.string().c_str());
#else
    setenv("CAN_DUDE_CONFIG_DIR", config_dir.c_str(), 1);
#endif
    ImGui::CreateContext();
    ImPlot::CreateContext();
    auto& io = ImGui::GetIO();
    io.IniFilename = nullptr;
    io.DisplaySize = ImVec2(1600, 900);
    io.DeltaTime = 1.0f / 60.0f;
    io.ConfigFlags |= ImGuiConfigFlags_DockingEnable;
    int result = 0;
    std::vector<char> font_data;
    try {
        std::ifstream font_file(FONT_FILE, std::ios::binary);
        if (!font_file) {
            throw std::runtime_error("Cannot read the bundled font");
        }
        font_data.assign(std::istreambuf_iterator<char>(font_file), std::istreambuf_iterator<char>());
        if (font_file.bad()) {
            throw std::runtime_error("Cannot finish reading the bundled font");
        }
        can_dude::load_ui_font(font_data.data(), font_data.size());
        unsigned char* pixels{};
        int width{}, height{};
        io.Fonts->GetTexDataAsRGBA32(&pixels, &width, &height);
        auto* font = io.Fonts->Fonts[0];
        const auto* narrow = font->FindGlyphNoFallback('i');
        const auto* wide = font->FindGlyphNoFallback('W');
        check(narrow && wide && narrow->AdvanceX == wide->AdvanceX,
              "The bundled UI font must render monospaced text");

        const auto fixture = std::filesystem::path(FIXTURE_DIR) / "basic.dbc";
        std::optional<std::filesystem::path> selected = fixture;
        bool picker_fails = false;
        int picker_calls = 0;
        can_dude::App app([&]() -> std::optional<std::filesystem::path> {
            ++picker_calls;
            if (picker_fails) {
                throw std::runtime_error("Native dialog failed");
            }
            return selected;
        });
        app.connection_settings() = {can_dude::kLoopbackAdapter, 250000};
        app.connect();
        app.start();
        check(app.error().empty() && app.snapshot().running,
              "Connect and Start must work before any DBC is loaded");
        for (int frame = 0; frame < 3; ++frame) {
            if (frame == 1) {
                app.browse();
                check(app.loaded_path() == fixture && app.error().empty(),
                      "Choosing a DBC must load it");
            }
            ImGui::NewFrame();
            app.render();
            ImGui::Render();
        }
        check(app.snapshot().connected && app.snapshot().running,
              "Loading a DBC must not drop the connection");
        app.stop();
        app.disconnect();
        selected.reset();
        app.browse();
        check(app.loaded_path() == fixture && app.error().empty(),
              "Cancelling the file picker must preserve the loaded DBC");
        picker_fails = true;
        app.browse();
        check(app.loaded_path() == fixture && app.error() == "Native dialog failed",
              "Dialog errors must be visible without discarding the DBC");
        picker_fails = false;
        selected = std::filesystem::path(FIXTURE_DIR) / "missing.dbc";
        app.browse();
        check(app.loaded_path() == fixture && !app.error().empty(),
              "Failed DBC loading must preserve the previous database");
        selected = fixture;
        app.browse();
        check(app.error().empty() && picker_calls == 5,
              "A subsequent successful selection must clear the error");

        const auto frame = [&] {
            ImGui::NewFrame();
            app.render();
            ImGui::Render();
        };
        check(app.warnings().empty() && !app.unsaved(), "A fresh load must not warn or be dirty");
#ifndef _WIN32
        app.connection_settings() = {"PCAN_USBBUS1", 500000};
        app.connect();
        check(!app.snapshot().connected && !app.error().empty(),
              "Connecting an unavailable adapter must show an error");
#endif
        app.connection_settings() = {"nonsense", 500000};
        app.connect();
        check(!app.snapshot().connected && !app.error().empty(),
              "Connecting an unknown adapter must show an error");
        app.start();
        check(!app.snapshot().running && !app.error().empty(), "Start needs a connection");
        app.connection_settings() = {can_dude::kLoopbackAdapter, 250000};
        app.connect();
        app.start();
        check(app.error().empty() && app.snapshot().connected && app.snapshot().running,
              "Loopback connect and start must succeed");
        frame();
        app.stop();
        check(app.snapshot().connected && !app.snapshot().running, "Stop must keep the connection");
        app.disconnect();
        check(!app.snapshot().connected, "Disconnect must close the adapter");

        check(!std::filesystem::exists(app.config_file()), "No config may exist before saving");
        app.save();
        check(app.error().empty() && std::filesystem::exists(app.config_file()) && !app.unsaved(),
              "Saving must write the config and clear the unsaved state");
        selected = fixture;
        app.browse();
        check(app.connection_settings().baud == 250000 && app.warnings().empty(),
              "Reopening the DBC must restore its saved connection settings");

        auto saved = can_dude::load_config(app.config_file());
        check(saved && !saved->messages.empty(), "Saved config must list the DBC messages");
        const auto target = saved->messages.size() - 1;
        saved->messages[target].simulate = true;
        saved->messages[target].decode = false;
        saved->messages[target].cycle_time = std::chrono::milliseconds{40};
        can_dude::save_config(app.config_file(), *saved);
        app.browse();
        const auto restored = app.snapshot().states.at(target);
        check(restored.simulate && !restored.decode && restored.cycle_time.count() == 40,
              "Reopening must restore per-message settings");
        check(app.warnings().empty() && !app.unsaved(), "Restored state starts clean");
        app.connection_settings().baud = 125000;
        check(app.unsaved(), "Editing settings must mark the config unsaved");
        frame();
        std::filesystem::remove_all(config_dir);
        std::cout << "Headless ImGui/ImPlot frames passed\n";
    } catch (const std::exception& error) {
        std::cerr << "UI test failed: " << error.what() << '\n';
        result = 1;
    }
    ImPlot::DestroyContext();
    ImGui::DestroyContext();
    return result;
}
