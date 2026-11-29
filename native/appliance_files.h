#pragma once

#include <filesystem>
#include <functional>
#include <memory>
#include <string>

namespace nord::ui { class Window; }

namespace nordwrite {

class Appearance;

class ApplianceFiles {
public:
    ApplianceFiles(nord::ui::Window& parent, Appearance& appearance);
    ~ApplianceFiles();
    using Opened = std::function<void(const std::filesystem::path& name, std::string bytes)>;
    using Saved = std::function<void(const std::filesystem::path& name)>;
    void openText(Opened complete);
    void saveText(std::string suggestedName, std::string bytes, Saved complete);

private:
    struct State;
    std::unique_ptr<State> state_;
};

} // namespace nordwrite
