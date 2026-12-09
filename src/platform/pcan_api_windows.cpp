#include "can_dude/pcan_transport.hpp"

#include <windows.h>

#include <filesystem>
#include <stdexcept>
#include <string>

// The mirrored signatures omit __stdcall, which only differs from the default on 32-bit x86.
static_assert(sizeof(void*) == 8, "PCAN-Basic loading supports x64 only");

namespace can_dude {
namespace {

HMODULE open_library() {
    if (HMODULE module = LoadLibraryW(L"PCANBasic.dll")) {
        return module;
    }
    const DWORD normal_error = GetLastError();
    const std::string dev_dir = CAN_DUDE_PCAN_DEV_DIR;
    if (!dev_dir.empty()) {
        const auto path = std::filesystem::path(dev_dir) / L"PCANBasic.dll";
        if (HMODULE module = LoadLibraryW(path.c_str())) {
            return module;
        }
    }
    throw std::runtime_error("PCANBasic.dll could not be loaded (Windows error " +
                             std::to_string(normal_error) +
                             "). PCAN-Basic is not distributed with this application; install PEAK's package so the DLL is on the search path.");
}

template <typename Function>
Function symbol(HMODULE module, const char* name) {
    const FARPROC address = GetProcAddress(module, name);
    if (!address) {
        throw std::runtime_error(std::string("PCANBasic.dll does not export ") + name);
    }
    // GetProcAddress returns a generic FARPROC; going through void(*)() keeps GCC's
    // -Wcast-function-type quiet.
    return reinterpret_cast<Function>(reinterpret_cast<void (*)()>(address));
}

PcanApi load() {
    // The library stays loaded for the life of the process, so the pointers never dangle.
    const HMODULE module = open_library();
    PcanApi api{};
    api.initialize = symbol<decltype(api.initialize)>(module, "CAN_Initialize");
    api.uninitialize = symbol<decltype(api.uninitialize)>(module, "CAN_Uninitialize");
    api.read = symbol<decltype(api.read)>(module, "CAN_Read");
    api.write = symbol<decltype(api.write)>(module, "CAN_Write");
    api.get_error_text = symbol<decltype(api.get_error_text)>(module, "CAN_GetErrorText");
    return api;
}

}

const PcanApi& load_pcan_api() {
    // A throwing initializer is retried on the next call.
    static const PcanApi api = load();
    return api;
}

}
