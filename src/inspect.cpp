#include "can_dude/database.hpp"

#include <iomanip>
#include <iostream>
#include <stdexcept>

int main(int argc, char** argv) {
    if (argc != 2) {
        std::cerr << "Usage: can_dude_inspect <file.dbc>\n";
        return 2;
    }
    try {
        const auto database = can_dude::Database::load(argv[1]);
        std::size_t signals = 0;
        std::size_t unsupported = 0;
        for (const auto& message : database->messages()) {
            signals += message.signals.size();
            std::cout << (message.extended ? "EXT " : "STD ") << std::hex
                      << message.id << std::dec << " " << message.name << " "
                      << message.signals.size() << " signals, " << message.cycle_time.count()
                      << " ms";
            if (!message.unsupported_reason.empty()) {
                ++unsupported;
                std::cout << " [unavailable: " << message.unsupported_reason << "]";
            }
            std::cout << '\n';
        }
        std::cout << database->messages().size() << " messages, " << signals
                  << " signals, " << unsupported << " unsupported messages\n";
        return 0;
    } catch (const std::exception& error) {
        std::cerr << "Error: " << error.what() << '\n';
        return 1;
    }
}
