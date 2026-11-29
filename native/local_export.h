#pragma once

#include "workspace_controls.h"

#include <base/user_api.h>
#include <base/paths.h>
#include <ui/file_chooser.h>
#include <filesystem>
#include <cstdlib>
#include <ui/dialog_window.h>
#include <ui/layout.h>
#include <ui/keys.h>
#include <ui/window.h>

#include <functional>
#include <memory>
#include <string>
#include <utility>
#include <vector>

namespace nordwrite {

class LocalExport {
public:
    using Saved = std::function<void(const std::string&)>;

    LocalExport(
        ui::Window& parent,
        Appearance& appearance,
        std::string executable)
        : parent_(parent)
        , appearance_(appearance)
        , api_("nord-write", std::move(executable))
    {}

    bool isBusy() const
    {
        return api_.isBusy() || choosing_;
    }

    void show(
        std::string suggestedName,
        std::string bytes,
        Saved saved,
        std::function<void()> removable = {})
    {
        if (isBusy() ||
            (panel_ && panel_->window()))
            return;

        bytes_ = std::move(bytes);
        saved_ = std::move(saved);
        removable_ = std::move(removable);
        folders_.clear();

        chooser_.reset();

        panel_ = std::make_unique<ui::DialogWindow>(
            &parent_, "Export document", 480);

        chooser_ = std::make_unique<ui::FileChooser>(
            panel_->window());

        chooser_->setMode(ui::FileChooser::Mode::OpenFolder);
        chooser_->setTitle("Choose export folder");
        chooser_->setAcceptLabel("Choose folder");

        panel_->setCloseVisible(false);

        auto* form = panel_->setContent<ui::Column>();

        const ui::LayoutHints fill{.fillWidth = true};

        form->setMargins({8, 0, 8, 8});
        form->setSpacing(10);

        auto* intro = form->addChild<ui::Label>(
            "Create a personal copy of this writing "
            "in your Documents directory.");

        intro->setWrap(true);
        intro->setLayoutHints(fill);

        form->addChild<ui::Label>("Location: Documents");

        folder_ = form->addChild<WorkField>(appearance_);
        folder_->setLayoutHints(fill);
        folder_->setPlaceholder(
            "Subfolder (optional)");

        auto* browsing = form->addChild<ui::Row>();
        browsing->setSpacing(8);
        browsing->setLayoutHints(fill);

        browse_ = browsing->addChild<WorkButton>(
            appearance_, "Browse...");

        browse_->setLayoutHints(fill);

        list_ = browsing->addChild<WorkButton>(
            appearance_, "List subfolders");

        list_->setLayoutHints(fill);

        children_ = form->addChild<WorkCombo>(
            appearance_);

        children_->setLayoutHints(fill);

        children_->setItems({
            "Browse to discover folders"
        });

        children_->setEnabled(false);

        form->addChild<ui::Label>("Document filename");

        filename_ = form->addChild<WorkField>(
            appearance_);

        filename_->setLayoutHints(fill);
        filename_->setText(suggestedName);

        auto* note = form->addChild<ui::Label>(
            "The User API will request permission "
            "before accessing your personal files. "
            "Your original writing stays in Nord Write.");

        note->setWrap(true);
        note->setLayoutHints(fill);

        feedback_ = form->addChild<ui::Label>();
        feedback_->setWrap(true);
        feedback_->setLayoutHints(fill);

        usb_ = nullptr;

        if (removable_) {
            usb_ = form->addChild<WorkButton>(
                appearance_,
                "Export to removable drive");

            usb_->setLayoutHints(fill);

            usb_->onClicked = [this] {
                if (isBusy()) return;

                auto action = std::move(removable_);

                panel_->close();

                if (action) action();
            };
        }

        auto* actions = form->addChild<ui::Row>();
        actions->setSpacing(8);

        cancel_ = actions->addChild<WorkButton>(
            appearance_, "Cancel");

        export_ = actions->addChild<WorkButton>(
            appearance_, "Export copy");

        cancel_->onClicked = [this] {
            close();
        };

        export_->onClicked = [this] {
            submit();
        };

        filename_->onAccepted = [this] {
            submit();
        };

        browse_->onClicked = [this] {
            chooseFolder();
        };

        list_->onClicked = [this] {
            browseFolders();
        };

        folder_->onTextChanged = [this] {
            folders_.clear();

            children_->setItems({
                "Browse to discover folders"
            });

            children_->setEnabled(false);
        };

        children_->onActivated = [this](int index) {
            if (index <= 0 ||
                size_t(index) > folders_.size())
                return;

            const auto name = folders_.at(index - 1);

            auto destination = folder_->text();

            if (!destination.empty())
                destination += "/";

            folder_->setText(destination + name);
        };

        panel_->window()->onCloseRequested = [this] {
            close();
        };

        panel_->window()->addShortcut(
            ui::NoModifier,
            ui::key::Escape,
            [this] { close(); });

        panel_->onClosed = [this] {
            bytes_.clear();
            saved_ = {};
            removable_ = {};
        };

        panel_->show();
    }

private:
    void close()
    {
        if (!isBusy() && panel_ && panel_->window())
            panel_->close();
    }

    void setBusy(bool busy)
    {
        folder_->setEnabled(!busy);
        filename_->setEnabled(!busy);
        browse_->setEnabled(!busy);
        list_->setEnabled(!busy);
        children_->setEnabled(
            !busy && !folders_.empty());

        cancel_->setEnabled(!busy);
        export_->setEnabled(!busy);

        if (usb_)
            usb_->setEnabled(!busy);
    }

    std::filesystem::path documentsRoot() const
    {
        // Match the current User API's home resolution.
        const char* home = std::getenv("HOME");

        return std::filesystem::path(
            home && *home
                ? std::string(home)
                : nord::base::paths::home()
        ) / "Documents";
    }

    void chooseFolder()
    {
        if (isBusy()) return;

        namespace fs = std::filesystem;

        const auto root =
            documentsRoot().lexically_normal();

        if (!root.is_absolute()) {
            feedback_->setText(
                "The Documents location is unavailable.");
            return;
        }

        choosing_ = true;

        setBusy(true);

        chooser_->setCurrentFolder(root.string());

        chooser_->onAccepted = [this, root](
            const auto& paths, const auto&) {

            choosing_ = false;

            setBusy(false);

            if (paths.empty()) return;

            const auto selected =
                fs::path(paths.front()).lexically_normal();

            const auto relative =
                selected.lexically_relative(root);

            if (!selected.is_absolute() ||
                relative.empty() ||
                *relative.begin() == "..") {

                feedback_->setText(
                    "Choose a folder inside Documents.");

                return;
            }

            folder_->setText(
                relative == "."
                    ? ""
                    : relative.string());

            feedback_->setText(
                "Destination selected. Exporting "
                "requires your permission.");
        };

        chooser_->onRejected = [this] {
            choosing_ = false;

            setBusy(false);

            feedback_->setText(
                "No folder selected. You can also "
                "use List subfolders.");
        };

        chooser_->open();
    }

    void browseFolders()
    {
        if (isBusy()) return;

        setBusy(true);

        feedback_->setText(
            "Waiting for directory permission...");

        const bool started = api_.request(
            "documents.folders",
            {
                {"folder", folder_->text()}
            },
            [this](auto result) {
                setBusy(false);

                if (!result.ok) {
                    feedback_->setText(result.error);
                    return;
                }

                folders_.clear();

                for (const auto& item :
                    result.data["directories"].toArray()) {

                    if (item.isString())
                        folders_.push_back(
                            item.toString());
                }

                std::vector<std::string> choices{
                    "Choose a subfolder..."
                };

                choices.insert(
                    choices.end(),
                    folders_.begin(),
                    folders_.end());

                children_->setItems(
                    std::move(choices));

                children_->setCurrentIndex(0);

                children_->setEnabled(
                    !folders_.empty());

                feedback_->setText(
                    folders_.empty()
                        ? "No subfolders found."
                        : "Choose a subfolder or export here.");
            });

        if (!started) {
            setBusy(false);

            feedback_->setText(
                "The User API is unavailable.");
        }
    }

    void submit()
    {
        if (isBusy()) return;

        const auto name = filename_->text();

        if (name.empty()) {
            feedback_->setText(
                "Enter a document filename.");
            return;
        }

        if (!name.ends_with(".md") &&
            !name.ends_with(".txt") &&
            !name.ends_with(".markdown")) {

            feedback_->setText(
                "Use a .md, .markdown or .txt filename.");

            return;
        }

        setBusy(true);

        feedback_->setText(
            "Waiting for export permission...");

        const bool started = api_.request(
            "documents.export_text",
            {
                {"folder", folder_->text()},
                {"filename", name},
                {"text", bytes_}
            },
            [this, name](auto result) {
                setBusy(false);

                if (!result.ok) {
                    feedback_->setText(result.error);
                    return;
                }

                auto complete = std::move(saved_);

                panel_->close();

                if (complete)
                    complete(name);
            });

        if (!started) {
            setBusy(false);

            feedback_->setText(
                "The User API is unavailable.");
        }
    }

    ui::Window& parent_;
    Appearance& appearance_;

    nord::base::UserApiClient api_;

    std::unique_ptr<ui::DialogWindow> panel_;
    std::unique_ptr<ui::FileChooser> chooser_;

    bool choosing_ = false;

    std::string bytes_;
    Saved saved_;
    std::function<void()> removable_;

    std::vector<std::string> folders_;

    WorkField* folder_{};
    WorkField* filename_{};
    WorkCombo* children_{};

    WorkButton* browse_{};
    WorkButton* list_{};
    WorkButton* cancel_{};
    WorkButton* export_{};
    WorkButton* usb_{};

    ui::Label* feedback_{};
};

} // namespace nordwrite
