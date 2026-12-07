#include "font.hpp"

#include <imgui.h>

#include <limits>
#include <stdexcept>

namespace can_dude {

void load_ui_font(void* data, std::size_t size) {
    if (!data || size == 0 || size > static_cast<std::size_t>(std::numeric_limits<int>::max())) {
        throw std::runtime_error("Roboto Mono Nerd Font resource is missing or invalid");
    }
    ImFontConfig config;
    config.FontDataOwnedByAtlas = false;
    // Load only the Latin glyphs currently used by the UI, not the whole icon atlas.
    if (!ImGui::GetIO().Fonts->AddFontFromMemoryTTF(
            data, static_cast<int>(size), 20.0f, &config)) {
        throw std::runtime_error("Cannot load Roboto Mono Nerd Font");
    }
}

}
