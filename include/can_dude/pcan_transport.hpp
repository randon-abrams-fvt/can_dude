#pragma once

#include "can_dude/transport.hpp"

#include <cstdint>

namespace can_dude {

// Mirrors the PCAN-Basic 5.1.0.1194 ABI that the transport uses, so portable code never
// includes PCANBasic.h. Values are checked against that header by hand.
struct PcanMsg {
    std::uint32_t id;
    std::uint8_t type;
    std::uint8_t len;
    std::uint8_t data[8];
};
static_assert(sizeof(PcanMsg) == 16, "TPCANMsg layout");

struct PcanApi {
    using Status = std::uint32_t;
    Status (*initialize)(std::uint16_t channel, std::uint16_t baud_code);
    Status (*uninitialize)(std::uint16_t channel);
    Status (*read)(std::uint16_t channel, PcanMsg* message);
    Status (*write)(std::uint16_t channel, PcanMsg* message);
    // The buffer holds at least 256 bytes, as the SDK requires.
    Status (*get_error_text)(Status status, char* buffer);
};

class PcanTransport final : public Transport {
public:
    // Throws std::runtime_error with the SDK's error text when the channel cannot be opened.
    PcanTransport(const PcanApi& api, std::uint16_t channel, std::uint32_t baud);
    ~PcanTransport() override;
    PcanTransport(const PcanTransport&) = delete;
    PcanTransport& operator=(const PcanTransport&) = delete;
    void send(const Frame& frame) override;
    std::optional<Frame> receive() override;

private:
    std::string describe(PcanApi::Status status, const char* action) const;
    PcanApi api_;
    std::uint16_t channel_;
};

// Windows only (src/platform/pcan_api_windows.cpp). Throws std::runtime_error when
// PCANBasic.dll or one of its functions cannot be found.
const PcanApi& load_pcan_api();

}
