#include "can_dude/pcan_transport.hpp"

#include <stdexcept>
#include <string>

namespace can_dude {
namespace {

// "PCAN_USBBUS1".."PCAN_USBBUS8" map to handles 0x51..0x58 (PCAN_USBBUS1..8).
std::optional<std::uint16_t> pcan_usb_handle(const std::string& adapter) {
    const std::string prefix = "PCAN_USBBUS";
    if (adapter.size() == prefix.size() + 1 && adapter.compare(0, prefix.size(), prefix) == 0) {
        const char digit = adapter.back();
        if (digit >= '1' && digit <= '8') {
            return static_cast<std::uint16_t>(0x50 + (digit - '0'));
        }
    }
    return std::nullopt;
}

}

TransportFactory default_transport_factory() {
    return [](const ConnectionSettings& settings) -> std::unique_ptr<Transport> {
        if (settings.adapter == kLoopbackAdapter) {
            return std::make_unique<LoopbackTransport>();
        }
        if (const auto handle = pcan_usb_handle(settings.adapter)) {
#ifdef _WIN32
            return std::make_unique<PcanTransport>(load_pcan_api(), *handle, settings.baud);
#else
            throw std::runtime_error("PCAN-Basic is only available on Windows");
#endif
        }
        throw std::runtime_error("Unknown adapter: " + settings.adapter);
    };
}

}
