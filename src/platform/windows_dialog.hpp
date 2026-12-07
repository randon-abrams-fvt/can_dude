#pragma once

#include <windows.h>

#include <filesystem>
#include <optional>

namespace can_dude {

std::optional<std::filesystem::path> choose_dbc_file(HWND owner);

}
