#include "app.hpp"

#include <imgui.h>
#include <implot.h>

#include <iostream>

int main() {
    ImGui::CreateContext();
    ImPlot::CreateContext();
    auto& io = ImGui::GetIO();
    io.IniFilename = nullptr;
    io.DisplaySize = ImVec2(1600, 900);
    io.DeltaTime = 1.0f / 60.0f;
    io.ConfigFlags |= ImGuiConfigFlags_DockingEnable;
    unsigned char* pixels{};
    int width{}, height{};
    io.Fonts->GetTexDataAsRGBA32(&pixels, &width, &height);
    int result = 0;
    try {
        can_dude::App app;
        for (int frame = 0; frame < 3; ++frame) {
            if (frame == 1) {
                app.open(std::filesystem::path(FIXTURE_DIR) / "basic.dbc");
            }
            ImGui::NewFrame();
            app.render();
            ImGui::Render();
        }
        std::cout << "Headless ImGui/ImPlot frames passed\n";
    } catch (const std::exception& error) {
        std::cerr << "UI test failed: " << error.what() << '\n';
        result = 1;
    }
    ImPlot::DestroyContext();
    ImGui::DestroyContext();
    return result;
}
