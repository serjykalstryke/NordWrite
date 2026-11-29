#pragma once
#include "library.h"
#include <functional>

namespace nord::ui { class Window; }
namespace nordwrite {
class Appearance;
class VersionPanel {
public:
    VersionPanel(nord::ui::Window&, Appearance&, Library&, std::function<bool()> flush, std::function<void()> refresh);
    ~VersionPanel();
    void show(const std::string& draft);
private:
    struct State;
    std::unique_ptr<State> state_;
};
}
