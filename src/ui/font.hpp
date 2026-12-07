#pragma once

#include <cstddef>

namespace can_dude {

// The font buffer must outlive the ImGui font atlas.
void load_ui_font(void* data, std::size_t size);

}
