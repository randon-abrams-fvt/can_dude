#pragma once

#include "can_dude/engine.hpp"

#include <array>

namespace can_dude {

class App {
public:
    void open(const std::filesystem::path& path);
    void render();

private:
    void messages(const Snapshot& snapshot);
    void signals(const Snapshot& snapshot);
    void trace(const Snapshot& snapshot);
    void plot(const Snapshot& snapshot);
    void load();
    std::array<char, 2048> path_{};
    std::shared_ptr<const Database> database_;
    Engine engine_;
    std::size_t selected_{};
    std::string error_;
    std::string plotted_name_;
    std::vector<double> plot_times_;
    std::vector<double> plot_values_;
};

}
