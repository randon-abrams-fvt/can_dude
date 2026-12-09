#pragma once

#include "can_dude/config.hpp"

#include <deque>
#include <functional>
#include <memory>
#include <optional>

namespace can_dude {

class Transport {
public:
    virtual ~Transport() = default;
    // Throws std::runtime_error when the frame cannot be sent.
    virtual void send(const Frame& frame) = 0;
    // Non-blocking. Returns nullopt when nothing is pending and throws std::runtime_error on a bus fault.
    virtual std::optional<Frame> receive() = 0;
};

// Receives exactly what was sent.
class LoopbackTransport final : public Transport {
public:
    void send(const Frame& frame) override;
    std::optional<Frame> receive() override;

private:
    std::deque<Frame> queue_;
};

// Called with the engine lock held. Throws std::runtime_error when the adapter cannot be opened.
using TransportFactory = std::function<std::unique_ptr<Transport>(const ConnectionSettings&)>;

// Loopback for kLoopbackAdapter, PcanTransport for PCAN_USBBUS1..8, otherwise throws.
TransportFactory default_transport_factory();

}
