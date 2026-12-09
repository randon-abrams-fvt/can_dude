#include "can_dude/transport.hpp"

namespace can_dude {

void LoopbackTransport::send(const Frame& frame) { queue_.push_back(frame); }

std::optional<Frame> LoopbackTransport::receive() {
    if (queue_.empty()) {
        return std::nullopt;
    }
    const auto frame = queue_.front();
    queue_.pop_front();
    return frame;
}

}
