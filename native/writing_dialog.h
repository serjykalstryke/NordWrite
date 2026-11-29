#pragma once

#include <ui/dialog_window.h>
#include <ui/keys.h>
#include <ui/window.h>

namespace nordwrite {

// Each sheet provides its own labeled dismissal action. Keep the toolkit's
// transient/modal behavior without duplicating the desktop window controls.
class WritingDialog : public nord::ui::DialogWindow {
public:
    WritingDialog(nord::ui::Window* parent, std::string title, double width)
        : DialogWindow(parent, std::move(title), width) {
        setCloseVisible(false);
        window()->addShortcut(nord::ui::NoModifier, nord::ui::key::Escape,
                              [this] { close(); });
    }
};
} // namespace nordwrite
