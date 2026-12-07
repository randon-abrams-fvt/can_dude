#include "windows_dialog.hpp"

#include <commdlg.h>

#include <array>
#include <stdexcept>
#include <string>

namespace can_dude {

std::optional<std::filesystem::path> choose_dbc_file(HWND owner) {
    std::array<wchar_t, 32768> path{};
    OPENFILENAMEW dialog{};
    dialog.lStructSize = sizeof(dialog);
    dialog.hwndOwner = owner;
    dialog.lpstrFilter = L"DBC files (*.dbc)\0*.dbc\0All files (*.*)\0*.*\0";
    dialog.nFilterIndex = 1;
    dialog.lpstrFile = path.data();
    dialog.nMaxFile = static_cast<DWORD>(path.size());
    dialog.lpstrTitle = L"Open DBC";
    dialog.Flags = OFN_EXPLORER | OFN_FILEMUSTEXIST | OFN_PATHMUSTEXIST | OFN_NOCHANGEDIR;
    if (GetOpenFileNameW(&dialog)) {
        return std::filesystem::path(path.data());
    }
    const auto error = CommDlgExtendedError();
    if (error != 0) {
        throw std::runtime_error("DBC file dialog failed (Windows dialog error " +
                                 std::to_string(error) + ")");
    }
    return std::nullopt;
}

}
