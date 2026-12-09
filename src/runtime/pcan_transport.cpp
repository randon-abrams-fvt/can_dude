#include "can_dude/pcan_transport.hpp"

#include <array>
#include <cstdio>
#include <stdexcept>
#include <string>

namespace can_dude {
namespace {

constexpr PcanApi::Status kOk = 0x00;
constexpr PcanApi::Status kQueueEmpty = 0x20;  // PCAN_ERROR_QRCVEMPTY
constexpr std::uint8_t kStandard = 0x00;       // PCAN_MESSAGE_STANDARD
constexpr std::uint8_t kExtended = 0x02;       // PCAN_MESSAGE_EXTENDED
// RTR, FD, BRS, ESI, ECHO, ERRFRAME and STATUS: none is a received classical data frame.
constexpr std::uint8_t kNotData = 0x01 | 0x04 | 0x08 | 0x10 | 0x20 | 0x40 | 0x80;

struct BaudCode {
    std::uint32_t baud;
    std::uint16_t code;
};
// PCAN_BAUD_* values, which are BTR0/BTR1 register contents.
constexpr std::array<BaudCode, 7> kBaudCodes{{{50000, 0x472F},
                                              {100000, 0x432F},
                                              {125000, 0x031C},
                                              {250000, 0x011C},
                                              {500000, 0x001C},
                                              {800000, 0x0016},
                                              {1000000, 0x0014}}};

std::uint16_t baud_code(std::uint32_t baud) {
    for (const auto& entry : kBaudCodes) {
        if (entry.baud == baud) {
            return entry.code;
        }
    }
    throw std::runtime_error("PCAN does not support a baud rate of " + std::to_string(baud));
}

}

PcanTransport::PcanTransport(const PcanApi& api, std::uint16_t channel, std::uint32_t baud)
    : api_(api), channel_(channel) {
    const auto status = api_.initialize(channel_, baud_code(baud));
    if (status != kOk) {
        throw std::runtime_error(describe(status, "initialize"));
    }
}

PcanTransport::~PcanTransport() { api_.uninitialize(channel_); }

std::string PcanTransport::describe(PcanApi::Status status, const char* action) const {
    std::array<char, 256> text{};
    char code[16];
    std::snprintf(code, sizeof code, "0x%X", static_cast<unsigned>(status));
    std::string result = std::string("PCAN ") + action + " failed (" + code + ")";
    if (api_.get_error_text(status, text.data()) == kOk && text[0] != '\0') {
        text.back() = '\0';
        result += std::string(": ") + text.data();
    }
    return result;
}

void PcanTransport::send(const Frame& frame) {
    if (frame.size > 8) {
        throw std::runtime_error("CAN frame payload exceeds 8 bytes");
    }
    if (frame.id > (frame.extended ? 0x1FFFFFFFu : 0x7FFu)) {
        throw std::runtime_error("CAN identifier does not fit the frame format");
    }
    PcanMsg message{};
    message.id = frame.id;
    message.type = frame.extended ? kExtended : kStandard;
    message.len = frame.size;
    for (std::uint8_t i = 0; i < frame.size; ++i) {
        message.data[i] = frame.data[i];
    }
    const auto status = api_.write(channel_, &message);
    if (status != kOk) {
        throw std::runtime_error(describe(status, "write"));
    }
}

std::optional<Frame> PcanTransport::receive() {
    for (;;) {
        PcanMsg message{};
        const auto status = api_.read(channel_, &message);
        if (status == kQueueEmpty) {
            return std::nullopt;
        }
        if (status != kOk) {
            throw std::runtime_error(describe(status, "read"));
        }
        if (message.type & kNotData) {
            continue;
        }
        if (message.len > 8) {
            throw std::runtime_error("PCAN returned a frame longer than 8 bytes");
        }
        Frame frame;
        frame.id = message.id;
        frame.extended = (message.type & kExtended) != 0;
        frame.size = message.len;
        for (std::uint8_t i = 0; i < frame.size; ++i) {
            frame.data[i] = message.data[i];
        }
        return frame;
    }
}

}
