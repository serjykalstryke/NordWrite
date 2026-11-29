#include "projectpanel.h"
#include "project_visuals.h"
#include "workspace_controls.h"
#include <ui/check_box.h>
#include <ui/combo_box.h>
#include "writing_dialog.h"
#include <ui/label.h>
#include <ui/layout.h>
#include <ui/text_field.h>
#include <ui/window.h>
#include <algorithm>

namespace nordwrite {
namespace ui = nord::ui;

struct ProjectPanel::State {
    ui::Window& window;
    Appearance& appearance;
    Projects& projects;
    std::function<bool()> flush;
    std::function<void(const WritingPlace&)> select;
    std::unique_ptr<ui::DialogWindow> dialog;
    std::string project;
    std::vector<Module> modules;
    int moduleIndex{};
    ui::TextField *title{}, *name{};
    ui::ComboBox *type{}, *module{};
    ui::Label *overview{}, *error{};
    WorkButton *up{}, *down{};
    ui::CheckBox* included{};

    ProjectAppearance personalization;

    ui::SidebarSpaceSelector* iconPicker{};
    ui::SidebarSpaceSelector* accentPicker{};

    ui::Label* iconLabel{};
    ui::Label* accentLabel{};

    void updatePersonalization()
    {
        iconPicker->setCurrentSpace(
            personalization.icon.empty()
                ? "automatic"
                : personalization.icon);

        accentPicker->setCurrentSpace(
            personalization.accent);

        iconLabel->setText(
            "Project icon: " +
            (personalization.icon.empty()
                ? std::string("Automatic")
                : personalization.icon));

        accentLabel->setText(
            "Project accent: " +
            personalization.accent);
    }

    void updateOverview() {
        std::string visible;
        for (const auto& item : modules) {
            if (!item.visible) continue;
            if (!visible.empty()) visible += "  ·  ";
            visible += item.title;
        }
        overview->setText(visible.empty() ? "Choose a module to show in the navigator." : visible);
    }

    void selectModule(int index) {
        moduleIndex = index;
        module->setCurrentIndex(index);
        name->setText(modules.at(index).title);
        included->setChecked(modules[index].visible);
        up->setEnabled(index > 0);
        down->setEnabled(index + 1 < static_cast<int>(modules.size()));
        updateOverview();
    }

    void rebuildChoices() {
        std::vector<std::string> choices;
        for (const auto& item : modules) choices.push_back(item.title);
        module->setItems(choices);
        selectModule(moduleIndex);
    }

    void move(int delta) {
        const int next = moduleIndex + delta;
        if (next < 0 || next >= static_cast<int>(modules.size())) return;
        std::swap(modules[moduleIndex],modules[next]);
        moduleIndex = next;
        rebuildChoices();
    }

    void save() {
        if (!flush()) { error->setText("Save your open writing before continuing."); return; }
        try {
            const bool creating = project.empty();
            std::string id = project;
            if (creating) {
                id = projects.create(
                    title->text(),
                    type->currentText(),
                    modules,
                    personalization).id;
            } else {
                projects.update(
                    id, title->text(),
                    modules, personalization);
            }
            auto selected = modules.begin() + moduleIndex;
            if (creating || !selected->visible)
                selected = std::find_if(modules.begin(), modules.end(), [](const auto& m){return m.visible;});
            WritingPlace where{id, selected->key};
            dialog->close();
            select(where);
        } catch (const std::exception& e) { error->setText(e.what()); }
    }

    void open(std::string projectId) {
        if (dialog && dialog->window()) return;
        if (!flush()) return;
        project = std::move(projectId);
        const bool creating = project.empty();
        modules = creating ? Projects::preset("Novel") : projects.modules(project);
        if (modules.empty()) return;
        Project existing;

        if (!creating) {
            const auto all = projects.list();

            const auto found = std::find_if(
                all.begin(), all.end(),
                [&](const auto& item) {
                    return item.id == project;
                });

            if (found == all.end()) return;

            existing = *found;
        }

        personalization = creating
            ? ProjectAppearance{}
            : existing.appearance;

        dialog = std::make_unique<WritingDialog>(
            &window,
            creating ? "New project" : "Project settings",
            500);

        auto* form = dialog->setContent<ui::Column>();

        const ui::LayoutHints fill{.fillWidth=true};

        form->setMargins({6, 0, 6, 6});
        form->setSpacing(6);

        form->addChild<ui::Label>("Project name");

        title = form->addChild<WorkField>(appearance);
        title->setLayoutHints(fill);
        title->setMaximumLength(200);
        title->setPlaceholder("Name your project");
        title->setText(existing.title);

        if (creating) {
            form->addChild<ui::Label>("Project type");

            type = form->addChild<WorkCombo>(
                appearance, Projects::kinds());

            type->setLayoutHints(fill);
            type->setCurrentIndex(0);

            type->onActivated = [this](int) {
                modules = Projects::preset(
                    type->currentText());

                moduleIndex = 0;
                rebuildChoices();
            };
        } else {
            form->addChild<ui::Label>(
                "Project type: " + existing.kind);
        }

        iconLabel = form->addChild<ui::Label>();

        iconPicker =
            form->addChild<ui::SidebarSpaceSelector>();

        iconPicker->setSpaces({
            {"automatic", "Automatic", "refresh"},
            {"book", "Book", "book"},
            {"feather", "Feather", "feather"},
            {"notebook", "Notebook", "notebook"},
            {"folder", "Folder", "folder"},
            {"globe", "Globe", "globe"},
            {"star", "Star", "star"},
            {"file", "Document", "file"}
        });

        iconPicker->onSpaceActivated =
            [this](const std::string& id) {
                personalization.icon =
                    id == "automatic" ? "" : id;

                updatePersonalization();
            };

        accentLabel = form->addChild<ui::Label>();

        accentPicker =
            form->addChild<ui::SidebarSpaceSelector>();

        using Palette = ui::SoftGlassPalette;

        accentPicker->setSpaces({
            {"system", "System appearance", "refresh",
                appearance.defaultPalette()},
            {"boreal", "Boreal", "folder", Palette::Boreal},
            {"arctic", "Arctic", "folder", Palette::Arctic},
            {"tundra", "Tundra", "folder", Palette::Tundra}
        });

        accentPicker->onSpaceActivated =
            [this](const std::string& id) {
                personalization.accent = id;
                updatePersonalization();
            };

        updatePersonalization();

        form->addChild<ui::Label>("Visible in your navigator");
        overview = form->addChild<ui::Label>();
        overview->setWrap(true);
        overview->setLayoutHints(fill);
        form->addChild<ui::Label>("Customize a module");
        module = form->addChild<WorkCombo>(appearance);
        module->setLayoutHints(fill);
        module->onActivated = [this](int index) { selectModule(index); };
        name = form->addChild<WorkField>(appearance);
        name->setLayoutHints(fill);
        name->setPlaceholder("Module name");
        name->setMaximumLength(200);
        name->onTextEdited = [this] {
            modules[moduleIndex].title = name->text();
            updateOverview();
        };
        name->onEditingFinished = [this] {
            // Keep the selector labels current after a rename.
            auto choices = module->items();
            choices[moduleIndex] = modules[moduleIndex].title;
            module->setItems(std::move(choices));
            module->setCurrentIndex(moduleIndex);
        };
        included = form->addChild<ui::CheckBox>("Show in navigator");
        included->onToggled = [this](bool value) {
            modules[moduleIndex].visible = value;
            updateOverview();
        };
        auto* order = form->addChild<ui::Row>();
        order->setSpacing(8);
        up = order->addChild<WorkButton>(appearance, "Move up");
        down = order->addChild<WorkButton>(appearance, "Move down");
        up->onClicked = [this]{ move(-1); };
        down->onClicked = [this]{ move(1); };
        error = form->addChild<ui::Label>();
        error->setWrap(true);
        error->setLayoutHints(fill);
        auto* buttons = form->addChild<ui::Row>();
        buttons->setSpacing(8);
        auto* commit = buttons->addChild<WorkButton>(appearance, creating ? "Create project" : "Save settings");
        commit->onClicked = [this]{ save(); };
        buttons->addChild<WorkButton>(appearance, "Cancel")->onClicked = [this]{ dialog->close(); };
        moduleIndex = 0;
        rebuildChoices();
        dialog->show();
        if (creating) title->setFocus();
    }
};

ProjectPanel::ProjectPanel(ui::Window& window, Appearance& style, Projects& projects, std::function<bool()> flush,
                           std::function<void(const WritingPlace&)> select)
    : state_(new State{window,style,projects,std::move(flush),std::move(select),{},{},{}}) {}
ProjectPanel::~ProjectPanel() = default;
void ProjectPanel::showNew() { state_->open({}); }
void ProjectPanel::showModules(const std::string& project) { state_->open(project); }

} // namespace nordwrite
