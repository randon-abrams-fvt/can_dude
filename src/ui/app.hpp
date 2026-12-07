#pragma once

#include "can_dude/engine.hpp"

#include <functional>
#include <optional>

namespace can_dude {

class App {
public:
    using FilePicker = std::function<std::optional<std::filesystem::path>()>;
    explicit App(FilePicker picker);
    void open(const std::filesystem::path& path);
    void browse();
    const std::filesystem::path& loaded_path() const noexcept;
    const std::string& error() const noexcept;
    void render();

private:
    void messages(const Snapshot& snapshot);
    void signals(const Snapshot& snapshot);
    void trace(const Snapshot& snapshot);
    void plot(const Snapshot& snapshot);
    FilePicker picker_;
    std::filesystem::path loaded_path_;
    std::shared_ptr<const Database> database_;
    Engine engine_;
    std::size_t selected_{};
    std::string error_;
    std::string plotted_name_;
    std::vector<double> plot_times_;
    std::vector<double> plot_values_;
};

}
