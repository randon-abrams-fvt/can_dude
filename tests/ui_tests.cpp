#include "app.hpp"
#include "font.hpp"

#include <imgui.h>
#include <implot.h>

#include <fstream>
#include <iostream>
#include <iterator>
#include <stdexcept>

namespace {

void check(bool condition, const char* message) {
    if (!condition) {
        throw std::runtime_error(message);
    }
}

}

int main() {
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
        std::cout << "Headless ImGui/ImPlot frames passed\n";
    } catch (const std::exception& error) {
        std::cerr << "UI test failed: " << error.what() << '\n';
        result = 1;
    }
    ImPlot::DestroyContext();
    ImGui::DestroyContext();
    return result;
}
