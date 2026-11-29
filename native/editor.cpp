#include "project_visuals.h"
// SPDX-License-Identifier: BSD-3-Clause
#include "library.h"
#include "product_profile.h"
#include "projects.h"
#include "projectpanel.h"
#include "workspace_controls.h"
#include "emphasis.h"
#include "versions.h"
#include "ui/split_view.h"
#include "ui/sidebar.h"
#include "ui/floating_canvas.h"
#include "ui/window_controls.h"
#include "ui/window_perimeter.h"
#include "ui/header_button.h"
#include "ui/softglass_palette.h"
#include "base/event_loop.h"
#include "appliance_files.h"
#include <cmath>
#include <string_view>
#include "base/settings.h"
#include "ui/combo_box.h"
#include "ui/scroll_view.h"
#include "cloud_panel.h"
#include "base/file.h"
#include "base/paths.h"
#include "base/strings.h"
#include "base/timer.h"
#include "ui/application.h"
#include "ui/button.h"
#include "writing_dialog.h"
#include "ui/file_chooser.h"
#include "ui/icon_image.h"
#include "ui/keys.h"
#include "ui/layout.h"
#include "ui/label.h"
#include "ui/list_view.h"
#include "ui/menu.h"
#include "ui/painter.h"
#include "ui/text_area.h"
#include "ui/text_field.h"
#include "ui/theme.h"
#include "ui/window.h"
#include "ui/window_header.h"

#include <algorithm>
#include <map>
#include <chrono>
#include <cwctype>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <string>

namespace nordwrite {
namespace ui = nord::ui;
namespace base = nord::base;
namespace fs = std::filesystem;
using namespace std::chrono_literals;

namespace {

std::string displayTitle(const std::string& title)
{
    return base::strings::trimmed(title).empty() ? "Untitled" : title;
}

std::string exportName(std::string title)
{
    // Treat a title as one filename even if it contains a slash or begins with a dot.
    for (char& c : title) {
        if (c == '/' || c == '\\' || static_cast<unsigned char>(c) < 32)
            c = '-';
    }
    if (title.empty() || title.front() == '.')
        title = "Draft" + title;
    if (title.size() > 160) {
        title.resize(160);
        while (!base::strings::isValidUtf8(title))
            title.pop_back();
    }
    return title + ".md";
}

std::string normalizeText(std::string text)
{
    if (text.find('\0') != std::string::npos || !base::strings::isValidUtf8(text))
        throw std::runtime_error("Choose a UTF-8 text or Markdown file.");
    if (text.starts_with("\xef\xbb\xbf"))
        text.erase(0, 3);
    size_t used = 0;
    for (size_t i = 0; i < text.size(); ++i) {
        if (text[i] == '\r') {
            if (i + 1 < text.size() && text[i + 1] == '\n') ++i;
            text[used++] = '\n';
        } else {
            text[used++] = text[i];
        }
    }
    text.resize(used);
    return text;
}

std::string readText(const fs::path& path)
{
    constexpr std::uintmax_t limit = 16 * 1024 * 1024;
    if (!fs::is_regular_file(path))
        throw std::runtime_error("Choose a regular text or Markdown file.");
    if (fs::file_size(path) > limit)
        throw std::runtime_error("Choose a text file of 16 MiB or less.");
    std::ifstream in(path, std::ios::binary);
    if (!in)
        throw std::runtime_error("The file could not be opened.");
    std::string text;
    char buffer[8192];
    while (in.read(buffer, sizeof(buffer)) || in.gcount()) {
        text.append(buffer, static_cast<size_t>(in.gcount()));
        if (text.size() > limit)
            throw std::runtime_error("Choose a text file of 16 MiB or less.");
    }
    if (!in.eof())
        throw std::runtime_error("The file could not be read.");
    return normalizeText(std::move(text));
}

size_t wordCount(const std::string& body)
{
    size_t words = 0;
    bool inWord = false;
    for (auto c : base::strings::utf8ToUtf32(body)) {
        if (std::iswalnum(c)) {
            if (!inWord)
                ++words;
            inWord = true;
        } else if (c != '\'' && c != U'’' && c != '-') {
            inWord = false;
        }
    }
    return words;
}

class Manuscript : public ui::TextArea {
public:
    void insert(const std::string& text)
    {
        ui::TextInputEvent event;
        event.commit = text;
        textInput(event);
    }

    std::pair<size_t,size_t> selectionRange() const
    {
        const size_t cursor=cursorPosition();
        if (!hasSelection()) return {cursor,cursor};
        const auto input=textInputState();
        const size_t anchor=cursor-input.cursor+input.anchor;
        return std::minmax(cursor,anchor);
    }

    bool marked(size_t width) const
    {
        const auto [begin,end]=selectionRange();
        return surroundingMark(text(),begin,end,width).has_value();
    }

    void wrap(const std::string& mark)
    {
        const auto [begin,end]=selectionRange();
        const auto enclosing=surroundingMark(text(),begin,end,mark.size());
        if (enclosing) {
            // Remove just this style. Keep both the text and nested emphasis intact.
            const auto contents=text().substr(enclosing->open+mark.size(),enclosing->close-enclosing->open-mark.size());
            select(enclosing->open,enclosing->close+mark.size());
            if (contents.empty()) eraseSelection(); else insert(contents);
            select(begin-mark.size(),end-mark.size());
        } else {
            insert(mark + selectedText() + mark);
            select(begin+mark.size(),end+mark.size());
        }
        setFocus();
        if (onCaretChanged) onCaretChanged();
    }

    std::function<void()> onCaretChanged;
    bool keyPress(const ui::KeyEvent& e) override {
        bool used=ui::TextArea::keyPress(e); if (onCaretChanged) onCaretChanged(); return used;
    }
    void pointerPress(const ui::PointerEvent& e) override {
        ui::TextArea::pointerPress(e); if (onCaretChanged) onCaretChanged();
    }
    void pointerRelease(const ui::PointerEvent& e) override {
        ui::TextArea::pointerRelease(e); if (onCaretChanged) onCaretChanged();
    }
    void eraseSelection()
    {
        if (hasSelection()) {
            ui::KeyEvent event{};
            event.key = ui::key::BackSpace;
            keyPress(event);
        }
    }

    void prefixLine(const std::string& prefix)
    {
        const size_t cursor = cursorPosition();
        const size_t start = cursor ? text().rfind('\n', cursor - 1) : std::string::npos;
        setCursorPosition(start == std::string::npos ? 0 : start + 1);
        insert(prefix);
        setCursorPosition(cursor + prefix.size());
        setFocus();
    }
};


class WorkspaceSplit final : public ui::SplitView {
public:
    void setSidebar(ui::FrostedSurface* sidebar)
    {
        sidebar_ = sidebar;
    }

protected:
    void layout() override
    {
        ui::SplitView::layout();

        auto* owner = window();

        if (!owner || !sidebar_)
            return;

        const auto& theme = ui::Theme::current();

        const bool available =
            !isCollapsed() &&
            theme.palette.has_value() &&
            !theme.reduceTransparency &&
            owner->backgroundGlassAvailable();

        sidebar_->setBackdropAvailable(available);

        if (available != glassActive_) {
            glassActive_ = available;

            if (available) {
                owner->setBackgroundColor(
                    ui::Color::rgb(0).withAlpha(0));

                owner->setTranslucentSubpixelText(false);
            } else {
                owner->setBackgroundGlass(std::nullopt);
                owner->setBackgroundColor(std::nullopt);
                owner->setTranslucentSubpixelText(true);

                lastGlass_.reset();
                lastBounds_.reset();
            }
        }

        if (!available)
            return;

        const auto roles = ui::softGlassColors(
            *theme.palette, theme.darkMode);

        ui::GlassMaterial glass;

        glass.blurSigma = 18.;
        glass.bevel = 8.;
        glass.depth = 10.;
        glass.displacement = 4.;
        glass.chroma = .01;
        glass.saturation = .85;

        glass.tintRed = roles.navigation.r / 255.;
        glass.tintGreen = roles.navigation.g / 255.;
        glass.tintBlue = roles.navigation.b / 255.;
        glass.tintAlpha = .16;

        if (lastGlass_ != glass) {
            owner->setBackgroundGlass(glass);
            lastGlass_ = glass;
        }

        if (lastBounds_ != localRect()) {
            owner->setBackgroundBlur(localRect(), 14.);
            lastBounds_ = localRect();
        }
    }

    void paint(ui::Painter& painter) override
    {
        painter.fillRect(
            contentPane()->geometry(),
            ui::Theme::current().background);
    }

private:
    ui::FrostedSurface* sidebar_ = nullptr;
    bool glassActive_ = false;
    std::optional<ui::GlassMaterial> lastGlass_;
    std::optional<ui::RectF> lastBounds_;
};

// The containing sidebar supplies the glass housing.
// This tree uses native navigation items without
// painting a second housing over the first.

class NavigationTree final : public ui::Sidebar {
protected:
    void paint(ui::Painter&) override {}
};

// Document-specific geometry remains independent
// of the floating tool panels.

class DocumentSurface final : public ui::View {
public:
    std::function<void()> onLayout;
    std::function<void(ui::Painter&)> onPaint;

protected:
    void layout() override
    {
        if (onLayout)
            onLayout();
    }

    void paint(ui::Painter& painter) override
    {
        if (onPaint)
            onPaint(painter);
    }
};

} // namespace

class Editor : public ui::View {
public:
    Editor(ui::Window& window, Library& library, bool appliance)
        : window_(window), library_(library), projects_(library), appliance_(appliance), appearance_(window),
          preferences_((library.path().parent_path() / "workspace.ini").string()), chooser_(&window),
          applianceFiles_(window, appearance_), confirm_(&window, "Delete writing?"), projectPanel_(window, appearance_, projects_,
            [this] { return flush(); }, [this](const WritingPlace& place) { switchPlace(place); }),
          versions_(window,appearance_,library,[this] { return flush(); },[this] { refresh(); }),
          cloud_(window, appearance_, library.path(), [this] { return flush(); },
                 [this] { return current_.id; }, [this] { refresh(); })
    {
        navigator_ = preferences_.boolValue("Workspace/Navigator", true);
        focus_ = button("Focus Mode", [this] { toggleFocus(); });
        cloudButton_ = button("Nord Cloud", [this] { if (flush()) cloud_.show(); });
        appearanceButton_ = button("Appearance", [this] { appearance_.show(); });

        moduleButton_ = button("Project settings", [this] { if (flush()) projectPanel_.showModules(place_.project); });
        newProject_ = button("New project", [this] { if (flush()) projectPanel_.showNew(); });
        auto* filter = addChild<WorkField>(appearance_);
        filter->setSearchIcon();
        filter_ = filter;
        filter_->setPlaceholder("Filter writings");
        filter_->onTextChanged = [this] { guard([&] { filterWritings(); }); };
        newWriting_ = button("New writing", [this] { newDraft(); });
        up_ = button("↑", [this] { reorder(-1); });
        down_ = button("↓", [this] { reorder(1); });
        up_->setToolTip("Move writing up");
        down_->setToolTip("Move writing down");

        undo_ = button("Undo", [this] { body_->undo(); body_->setFocus(); });
        redo_ = button("Redo", [this] { body_->redo(); body_->setFocus(); });
        style_ = combo({"Paragraph", "Heading", "Subheading", "List item", "Quote"}, "Markdown paragraph style",
                       [this](int i) { lineStyle(i); });
        font_ = combo({"Liberation Serif", "Liberation Sans", "Liberation Mono", "DejaVu Serif"}, "Writing view font",
                      [this](int) { applyViewStyle(); });
        size_ = combo({"14","16","18","20","22","24","28","32"}, "Writing view font size",
                      [this](int) { applyViewStyle(); });
        bold_ = button("Bold", [this] { body_->wrap("**"); });
        italic_ = button("Italic", [this] { body_->wrap("*"); });
        align_ = combo({"Left", "Center", "Right"}, "Writing view alignment", [this](int) { applyViewStyle(); });
        indent_ = button("Indent", [this] { body_->prefixLine("    "); });
        outdent_ = button("Outdent", [this] { outdent(); });
        find_ = button("Find / Replace", [this] { openFind(); });
        history_ = button("Versions", [this] { if (flush() && !current_.id.empty()) versions_.show(current_.id); });
        previewButton_ = button("Read", [this] { toggleRead(); });
        for (auto* key : {undo_,redo_,bold_,italic_,indent_,outdent_}) key->setSymbolOnly(true);
        for (auto* control : {style_, font_, size_, align_}) control->setName(control == style_ ? "Style" :
            control == font_ ? "Font" : control == size_ ? "Size" : "Alignment");

        title_ = addChild<ui::TextField>();
        title_->setPlaceholder("Untitled writing");
        title_->setFrameVisible(false);
        title_->setFontFamily("Liberation Serif");
        title_->setFontSize(32);
        title_->setFontWeight(600);
        title_->setTextMargins(0, 0);
        title_->onTextChanged = [this] { changed(); };
        title_->onAccepted = [this] { body_->setFocus(); };
        body_ = addChild<Manuscript>();
        body_->setName("Manuscript");
        body_->setFont("Liberation Serif", 22, 400);
        body_->setFrameVisible(false);
        body_->setPadding({});
        body_->setPersistentSelection(true);
        body_->setWrapMode(ui::TextArea::WrapMode::Wrap);
        body_->setPlaceholder("Start writing…");
        body_->onTextChanged = [this] { changed(); };
        body_->onCaretChanged = [this] { updateEmphasis(); };
        preview_ = addChild<ui::ScrollView>();
        rendered_ = preview_->setContent<ui::Label>();
        rendered_->setWrap(true);

        count_ = label("", 12);
        count_->setTextAlignment(ui::Label::TextAlignment::Right);
        status_ = label("", 12);
        location_ = label("", 12, 600);
        search_ = addChild<WorkField>(appearance_);
        search_->setPlaceholder("Find text");
        search_->onAccepted = [this] { findNext(); };
        replacement_ = addChild<WorkField>(appearance_);
        replacement_->setPlaceholder("Replace with");
        replacement_->onAccepted = [this] { replaceMatch(); };
        next_ = button("Next", [this] { findNext(); });
        replace_ = button("Replace", [this] { replaceMatch(); });
        endFind_ = button("Done", [this] { showFind(false); });

        emptyNew_ = button("New writing", [this] { newDraft(); });
        section_ = label("", 28, 600);
        section_->setFontFamily("Liberation Serif");
        path_ = addChild<WorkField>(appearance_);
        path_->setPlaceholder("Full path to file");
        path_->onAccepted = [this] { submitFile(); };
        browse_ = button("Browse…", [this] { browse(); });
        submit_ = button("Export", [this] { submitFile(); });
        back_ = button("Back to writing", [this] { page(Page::Write); });
        import_ = button("Import", [this] { filePage(Page::Import); });
        export_ = button("Export", [this] { filePage(Page::Export); });
        move_ = button("Move to…", [this] { moveTo(); });
        delete_ = button("Delete…", [this] { deleteLocal(); });
        chooser_.setFilters({{"Markdown and text", {"*.md","*.markdown","*.txt"}, {}}, {"All files", {"*"}, {}}});
        chooser_.onAccepted = [this](const auto& paths, const auto&) { if (!paths.empty()) path_->setText(paths.front()); };
        chooser_.onRejected = [this] { path_->setFocus(); };
        saveTimer_.setSingleShot(true);
        saveTimer_.onTimeout = [this] { flush(); };
        buildWorkspace();

        appearance_.onChanged([this] { updateAppearance(); });
        updateAppearance();
        initShortcuts();
        place_ = {preferences_.stringValue("Workspace/Project", "inbox"), preferences_.stringValue("Workspace/Module", "writings")};
        reloadPlace(preferences_.stringValue("Workspace/Writing"));
        if (current_.id.empty() && library_.list().empty() && place_.project == "inbox") {
            display(projects_.createWriting(place_.project, place_.module));
            reloadPlace(current_.id);
        }
        page(Page::Write);
        window_.onCloseRequested = [this] { if (flush()) ui::Application::instance()->quit(); };
    }

    void start(const fs::path& input)
    {
        if (!current_.id.empty()) body_->setFocus();
        if (!input.empty()) guard([&] { import(input); });
    }

    bool flush()
    {
        saveTimer_.stop();
        if (!dirty_ || current_.id.empty()) return true;
        try {
            Draft updated = current_;
            updated.title = title_->text();
            updated.body = body_->text();
            bool refreshList = current_.title != updated.title;
            try {
                library_.save(updated);
                current_ = std::move(updated);
                message(savedMessage());
            } catch (const StaleDraft&) {
                display(library_.recover(current_, displayTitle(updated.title) + " (recovered)", updated.body));
                refreshList = true;
                remember();
                message("Saved edits in a recovered writing.");
            }
            dirty_ = false;
            updateCount();
            if (refreshList) updateTitles();
            return true;
        } catch (const std::exception& error) {
            message(std::string("Changes pending · ") + error.what());
            return false;
        }
    }

protected:
    void layout() override
    {
        split_->setGeometry(localRect());
    }

private:
    enum class Page { Write, Import, Export };
    template<typename F> void guard(F f) {
        try { f(); } catch (const std::exception& error) { message(error.what()); }
    }
    ui::Label* label(std::string text, int size, int weight = 400) {
        auto* l = addChild<ui::Label>(std::move(text));
        l->setFontSize(size); l->setWeight(weight); l->setVerticallyCentered(true);
        return l;
    }
    WorkButton* button(std::string text, std::function<void()> fn) {
        auto* b = addChild<WorkButton>(appearance_,text);
        b->onClicked = std::move(fn);
        return b;
    }
    ui::ComboBox* combo(std::vector<std::string> choices, const std::string& purpose, std::function<void(int)> fn) {
        auto* c = addChild<WorkCombo>(appearance_,std::move(choices));
        if (purpose=="Current project" || purpose=="Current writing") c->setLeadingIcon(purpose);
        c->setToolTip(purpose); c->setName(purpose); c->onActivated = std::move(fn);
        return c;
    }
    void buildWorkspace()
    {
        split_ = addChild<WorkspaceSplit>();

        split_->setLeadingWidth(260.);
        window_.setTopDragHeight(42.);

        sidebar_ = split_->leadingPane()
            ->addChild<ui::FrostedSurface>(
                ui::FrostedRole::Navigation);

        split_->setSidebar(sidebar_);

        sidebar_->setMargins({12., 50., 12., 12.});
        sidebar_->setSpacing(8.);

        sidebar_->setLayoutHints({
            .fillWidth = true,
            .fillHeight = true
        });

        auto* controls = split_->topLeadingControls();

        windowControls_ =
            controls->addChild<ui::WindowControls>();

        collapse_ =
            controls->addChild<ui::HeaderButton>("", 26.);

        collapse_->setMovesWindow(false);

        collapse_->onClicked = [this] {
            toggleNavigator();
        };

        // Transfer ownership rather than recreating
        // the writing controls and their callbacks.

        auto adopt = [this](
            ui::View* parent,
            ui::View* child,
            ui::LayoutHints hints = {})
        {
            child->setLayoutHints(hints);

            auto owned = takeChild(child);

            if (!owned)
                throw std::runtime_error(
                    "Could not migrate workspace control.");

            parent->addChild(std::move(owned));
        };

        const ui::LayoutHints fill{
            .fillWidth = true
        };

        projectsHeading_ = label("Projects", 12, 600);
        adopt(sidebar_, projectsHeading_, fill);

        adopt(sidebar_, filter_, fill);

        treeScroll_ =
            sidebar_->addChild<ui::ScrollView>();

        treeScroll_->setElastic(false);

        treeScroll_->setLayoutHints({
            .fillWidth = true,
            .fillHeight = true
        });

        adopt(sidebar_, location_, fill);

        auto* writingActions =
            sidebar_->addChild<ui::Row>();

        writingActions->setSpacing(4.);
        writingActions->setLayoutHints(fill);

        adopt(writingActions, newWriting_, {
            .fillWidth = true
        });

        adopt(writingActions, up_, {
            .preferredWidth = 28.
        });

        adopt(writingActions, down_, {
            .preferredWidth = 28.
        });

        adopt(sidebar_, moduleButton_, fill);
        adopt(sidebar_, newProject_, fill);

        // Switch between application-managed project spaces.
        projectSelector_ =
            sidebar_->addChild<ui::SidebarSpaceSelector>();

        projectSelector_->onSpaceActivated =
            [this](const std::string& id) {
                ui::Application::instance()->loop().post(
                    [this, id] {
                        switchPlace({id, ""});
                    });
            };

        // Persistent application settings footer.
        auto* footer = sidebar_->addChild<ui::Column>();
        footer->setMargins({0., 8., 0., 0.});
        footer->setSpacing(4.);
        footer->setLayoutHints(fill);

        settingsHeading_ = label("Settings", 12, 600);
        adopt(footer, settingsHeading_, fill);
        adopt(footer, appearanceButton_, fill);

        // The document fills the content pane.

        canvas_ = split_->contentPane()
            ->addChild<ui::FloatingCanvas>();

        canvas_->setLayoutHints({
            .fillWidth = true,
            .fillHeight = true
        });

        document_ = canvas_->content()
            ->addChild<DocumentSurface>();

        document_->setLayoutHints({
            .fillWidth = true,
            .fillHeight = true
        });

        document_->setClipsChildren(true);

        for (ui::View* view :
            std::vector<ui::View*>{
                title_, body_, preview_, section_,
                path_, browse_, submit_, back_,
                emptyNew_
            }) {
            adopt(document_, view);
        }

        document_->onLayout = [this] {
            layoutDocument();
        };

        document_->onPaint = [this](ui::Painter& p) {
            p.fillRect(
                document_->localRect(),
                appearance_.paper());

            if (page_ == Page::Write &&
                !current_.id.empty()) {
                const auto r = title_->geometry();

                p.drawHorizontalLine(
                    r.x, r.bottom() + 7.,
                    r.width,
                    appearance_.paperInk().withAlpha(.32));
            }
        };

        // Small groups of controls replace the ribbon.

        auto row = [](ui::Column* parent) {
            auto* result =
                parent->addChild<ui::Row>();

            result->setSpacing(4.);
            return result;
        };

        auto item = [&](ui::Row* parent,
                        ui::View* view,
                        double width)
        {
            adopt(parent, view, {
                .preferredWidth = width,
                .preferredHeight = 32.
            });
        };

        formatting_ = canvas_->addCollapsiblePanel(
            ui::FloatingAnchor::TopRight,
            "Format");

        auto* formatting = formatting_->expandedContent();

        auto* edits = row(formatting);

        item(edits, undo_, 34.);
        item(edits, redo_, 34.);
        item(edits, bold_, 34.);
        item(edits, italic_, 34.);
        item(edits, indent_, 34.);
        item(edits, outdent_, 34.);

        auto* typography = row(formatting);

        item(typography, font_, 155.);
        item(typography, size_, 68.);

        auto* paragraph = row(formatting);

        item(paragraph, style_, 130.);
        item(paragraph, align_, 93.);

        formatting_->setCollapsed(true);

        // Document-level commands.

        documentTools_ = canvas_->addCollapsiblePanel(
            ui::FloatingAnchor::TopRight,
            "Document");

        auto* documentTools =
            documentTools_->expandedContent();

        adopt(documentTools, find_, fill);
        adopt(documentTools, previewButton_, fill);
        adopt(documentTools, history_, fill);
        adopt(documentTools, import_, fill);
        adopt(documentTools, export_, fill);
        adopt(documentTools, move_, fill);
        adopt(documentTools, delete_, fill);

        documentTools_->setCollapsed(true);

        // Application-level commands.

        workspaceTools_ = canvas_->addCollapsiblePanel(
            ui::FloatingAnchor::TopRight,
            "Workspace");

        auto* workspace =
            workspaceTools_->expandedContent();

        adopt(workspace, cloudButton_, fill);
        adopt(workspace, focus_, fill);

        workspaceTools_->setCollapsed(true);

        // Find and replace is an independent overlay.

        searchPanel_ = canvas_->addPanel(
            ui::FloatingAnchor::TopCenter);

        adopt(searchPanel_, search_, {
            .fillWidth = true,
            .preferredWidth = 220.
        });

        adopt(searchPanel_, replacement_, {
            .fillWidth = true,
            .preferredWidth = 220.
        });

        auto* findActions = row(searchPanel_);

        item(findActions, next_, 64.);
        item(findActions, replace_, 72.);
        item(findActions, endFind_, 64.);

        searchPanel_->setRequestedVisible(false);

        // Save status is information, not a footer.

        auto* statusPanel = canvas_->addPanel(
            ui::FloatingAnchor::BottomRight);

        auto* statusRow = row(statusPanel);

        status_->setElide(ui::Label::Elide::Right);

        item(statusRow, status_, 180.);
        item(statusRow, count_, 80.);

        body_->onCaretGeometryChanged = [this] {
            if (!body_->hasFocus() ||
                !body_->isVisible())
                return;

            auto caret = body_->caretRectangle();

            const auto position =
                canvas_->mapFromWindow(
                    body_->mapToWindow(caret.topLeft()));

            caret.x = position.x;
            caret.y = position.y;

            canvas_->setProtectedRect(caret);
        };
    }

    void layoutDocument()
    {
        const auto bounds = document_->localRect();

        const double inset = std::min(
            bounds.width / 4.,
            std::max(
                24., (bounds.width - 702.) / 2.));

        const double width = std::max(
            0., bounds.width - 2. * inset);

        const double y = 54.;

        title_->setGeometry({
            inset, y, width, 43.
        });

        const ui::RectF manuscript{
            inset, y + 62., width,
            std::max(1., bounds.height - y - 79.)
        };

        body_->setGeometry(manuscript);
        preview_->setGeometry(manuscript);

        section_->setGeometry({
            inset, y, width, 46.
        });

        const double fieldY = y + 58.;

        path_->setGeometry({
            inset, fieldY,
            std::max(0., width - 96.), 34.
        });

        browse_->setGeometry({
            inset + std::max(0., width - 90.),
            fieldY, 90., 34.
        });

        submit_->setGeometry({
            inset, fieldY + 50., 112., 34.
        });

        back_->setGeometry({
            inset + 120., fieldY + 50., 130., 34.
        });

        emptyNew_->setGeometry({
            inset, fieldY, 134., 34.
        });
    }

    void updateAppearance()
    {
        title_->setTextColor(appearance_.paperInk());
        body_->setTextColor(appearance_.paperInk());
        rendered_->setColor(appearance_.paperInk());

        projectsHeading_->setColor(
            appearance_.navigationMuted());

        settingsHeading_->setColor(
            appearance_.navigationMuted());

        location_->setColor(
            appearance_.onNavigation());

        body_->setSelectionColors(
            ui::Theme::current().highlight,
            ui::Theme::current().highlightedText);

        document_->requestPaint();
        requestLayout();
        requestPaint();
    }

    void message(const std::string& value) {
        status_->setText(value);
        status_->setToolTip(value);
    }
    std::string savedMessage() const {
        return current_.shared ? "Saved on device · Nord Cloud" : "Saved on this device";
    }
    void updateCount() {
        const size_t words = wordCount(body_->text());
        count_->setText(std::to_string(words) + (words == 1 ? " word" : " words"));
    }
    void updateEmphasis() {
        if (loading_ || current_.id.empty()) return;
        bold_->setSelected(body_->marked(2)); italic_->setSelected(body_->marked(1));
    }
    void changed() {
        if (loading_ || current_.id.empty()) return;
        updateEmphasis();
        dirty_ = true;
        message("Saving…");
        if (!saveTimer_.isActive()) saveTimer_.start(350ms);
    }

    void display(Draft draft) {
        const bool switching = draft.id != current_.id;
        const bool different = switching || draft.body != body_->text() || draft.title != title_->text();
        current_ = std::move(draft);
        if (different) {
            const size_t cursor = switching ? 0 : body_->cursorPosition();
            loading_ = true;
            // Widget setText leaves undo intact if the string is unchanged.
            if (switching && current_.body == body_->text()) body_->setText(current_.body.empty() ? " " : "");
            if (switching && current_.title == title_->text()) title_->setText(current_.title.empty() ? " " : "");
            body_->setText(current_.body);
            title_->setText(current_.title);
            body_->setCursorPosition(std::min(cursor, current_.body.size()));
            loading_ = false;
            updateCount();
        }
        saveTimer_.stop(); dirty_ = false;
        if (!current_.id.empty()) {
            setViewStyle(projects_.viewStyle(current_.id));
            message(savedMessage());
        } else {
            message("");
        }
        if (reading_) buildPreview();
        if (current_.id.empty()) { bold_->setSelected(false); italic_->setSelected(false); }
        else updateEmphasis();
    }

    void syncControls() {
        const bool write = page_ == Page::Write;
        const bool hasWriting = !current_.id.empty();
        const bool editing = write && hasWriting && !reading_;
        if (!write) findVisible_ = false;
        windowControls_->setVisible(
            !appliance_ && !fullFocus_);

        split_->setCollapsed(!navigator_);

        collapse_->setGlyph(
            navigator_ ? "chevron-left"
                       : "chevron-right", 16.);

        collapse_->setToolTip(
            navigator_ ? "Hide sidebar"
                       : "Show sidebar");

        canvas_->setTopInset(
            navigator_ ? 12. : 50.);
        focus_->setSelected(fullFocus_);

        previewButton_->setSelected(reading_);
        previewButton_->setText(reading_ ? "Write" : "Read");
        title_->setVisible(write && hasWriting);
        title_->setReadOnly(reading_);
        body_->setVisible(editing);
        preview_->setVisible(write && hasWriting && reading_);
        count_->setVisible(hasWriting);
        for (ui::View* v : std::vector<ui::View*>{undo_,redo_,style_,bold_,italic_,indent_,outdent_,find_}) v->setEnabled(editing);
        for (ui::View* v : std::vector<ui::View*>{font_,size_,align_,previewButton_}) v->setEnabled(hasWriting && write);
        for (ui::View* v : std::vector<ui::View*>{path_,browse_,submit_,back_}) v->setVisible(!write);
        for (ui::View* v : std::vector<ui::View*>{search_,replacement_,next_,replace_,endFind_}) v->setVisible(editing && findVisible_);
        searchPanel_->setRequestedVisible(
            editing && findVisible_);

        if (!editing)
            canvas_->setProtectedRect(std::nullopt);

        emptyNew_->setVisible(write && !hasWriting);
        section_->setVisible(!write || !hasWriting);
        section_->setText(write ? "No writings here yet" : page_ == Page::Import ? "Import a writing" : "Export Markdown");
        history_->setEnabled(hasWriting);
        move_->setEnabled(hasWriting);
        delete_->setEnabled(hasWriting && !current_.shared); export_->setEnabled(hasWriting);
        auto it = std::find_if(writings_.begin(),writings_.end(),[this](const Entry& e){ return e.id == current_.id; });
        up_->setEnabled(it != writings_.end() && it != writings_.begin());
        down_->setEnabled(it != writings_.end() && std::next(it) != writings_.end());
        requestLayout(); requestPaint();
    }
    void page(Page p) {
        page_ = p; syncControls();
        if (p != Page::Write) path_->setFocus();
        else if (current_.id.empty()) emptyNew_->setFocus();
        else if (!reading_) body_->setFocus();
    }

    void remember() {
        preferences_.setValue("Workspace/Project",place_.project);
        preferences_.setValue("Workspace/Module",place_.module);
        preferences_.setValue("Workspace/Writing",current_.id);
        preferences_.sync();
    }
    void updateTitles()
    {
        writings_ = projects_.writings(
            place_.project, place_.module);

        filterWritings();
    }

    void filterWritings()
    {
        struct Destination {
            WritingPlace place;
            std::string writing;
        };

        std::vector<Destination> destinations;

        if (!treeFiltering_) {
            for (const auto& [key, group] : treeGroups_)
                treeExpansion_[key] = group->isExpanded();
        }

        const auto query =
            base::strings::toAsciiLower(filter_->text());

        const bool filtering = !query.empty();

        auto tree = std::make_unique<NavigationTree>();

        const auto active = std::find_if(
            allProjects_.begin(), allProjects_.end(),
            [this](const auto& item) {
                return item.id == place_.project;
            });

        if (active != allProjects_.end())
            tree->setNavigationPalette(
                projectPalette(active->appearance.accent));
        tree->setMargins({0., 0., 22., 0.});

        decltype(treeGroups_) newGroups;

        int selected = -1;

        for (const auto& module : modules_) {
            const bool activeModule =
                module.key == place_.module;

            const NavigationKey moduleKey{
                place_.project, module.key
            };

            auto entries = projects_.writings(
                place_.project, module.key);

            if (filtering) {
                std::erase_if(entries, [&](const auto& entry) {
                    return base::strings::toAsciiLower(
                        entry.title).find(query)
                        == std::string::npos;
                });

                if (entries.empty())
                    continue;
            }

            // Empty modules remain directly selectable.
            if (entries.empty()) {
                tree->addDestination(module.title, "folder");

                if (activeModule && current_.id.empty())
                    selected = int(destinations.size());

                destinations.push_back({
                    {place_.project, module.key}, ""
                });

                continue;
            }

            const auto previous =
                treeExpansion_.find(moduleKey);

            const bool expanded = filtering ||
                (previous == treeExpansion_.end()
                    ? activeModule : previous->second);

            auto* group = tree->addGroup(
                module.title, expanded);

            newGroups.emplace_back(moduleKey, group);

            for (const auto& entry : entries) {
                group->addDestination(
                    displayTitle(entry.title), "file");

                if (entry.id == current_.id)
                    selected = int(destinations.size());

                destinations.push_back({
                    {place_.project, module.key}, entry.id
                });
            }
        }

        if (filtering && destinations.empty()) {
            auto* empty = tree->addChild<ui::Label>(
                "No matching writings");

            empty->setColor(
                appearance_.navigationMuted());

            empty->setLayoutHints({
                .fillWidth = true
            });
        }

        tree->setCurrentIndex(selected);

        tree->onCurrentChanged = [
            this,
            destinations = std::move(destinations)
        ](int index) {
            if (index < 0 ||
                size_t(index) >= destinations.size())
                return;

            const auto destination =
                destinations[size_t(index)];

            // Rebuilding a navigation tree from its
            // own activation callback would destroy
            // the currently executing control.

            ui::Application::instance()->loop().post(
                [this, destination] {
                    guard([&] {
                        if (!flush()) {
                            reloadSelectorsAfterFailedSave();
                            return;
                        }

                        place_ = destination.place;

                        reloadPlace(
                            destination.writing);

                        page(Page::Write);
                    });
                });
        };

        treeScroll_->setContentView(std::move(tree));
        treeGroups_ = std::move(newGroups);
        treeFiltering_ = filtering;
    }

    void reloadPlace(std::string wanted) {
        allProjects_ = projects_.list();
        if (allProjects_.empty()) throw std::runtime_error("No writing projects are available.");
        auto project = std::find_if(allProjects_.begin(),allProjects_.end(),[&](auto& p){return p.id == place_.project;});
        if (project == allProjects_.end()) project = allProjects_.begin();
        place_.project = project->id;

        sidebar_->setPaletteOverride(
            projectPalette(project->appearance.accent));
        modules_ = projects_.modules(project->id);
        std::erase_if(modules_, [](const auto& m) { return !m.visible; });
        if (modules_.empty()) throw std::runtime_error("No visible project modules.");
        auto module = std::find_if(modules_.begin(),modules_.end(),[&](auto& m){return m.key == place_.module;});
        if (module == modules_.end()) module = modules_.begin();
        place_.module = module->key;

        location_->setText(module->title); location_->setToolTip(project->title + " / " + module->title);

        writings_ = projects_.writings(place_.project,place_.module);
        auto item = std::find_if(writings_.begin(),writings_.end(),[&](auto& e){return e.id==wanted;});
        if (item == writings_.end()) item = writings_.begin();
        display(item == writings_.end() ? Draft{} : library_.load(item->id));
        updateTitles(); syncControls(); remember();

        // Reflect the successfully loaded project.
        projectsHeading_->setText(project->title);
        projectsHeading_->setToolTip(
            project->title + " / " + project->kind);

        std::vector<ui::SidebarSpaceSelector::Space> spaces;

        for (const auto& item : allProjects_) {
            spaces.push_back({
                item.id,
                item.title,
                projectIcon(item.kind, item.appearance),
                projectPalette(item.appearance.accent)
            });
        }

        projectSelector_->setSpaces(std::move(spaces));
        projectSelector_->setCurrentSpace(place_.project);
    }
    void switchPlace(WritingPlace place) {
        guard([&] {
            if (!flush()) { reloadSelectorsAfterFailedSave(); return; }
            const bool same = place.project == place_.project && place.module == place_.module;
            filter_->setText(""); place_ = std::move(place);
            reloadPlace(same ? current_.id : ""); page(Page::Write);
        });
    }
    void selectWriting(const std::string& id) {
        guard([&] {
            if (!flush()) { reloadSelectorsAfterFailedSave(); return; }
            display(library_.load(id));
            updateTitles(); remember(); page(Page::Write);
        });
    }
    void reloadSelectorsAfterFailedSave() {
        filterWritings();
    }
    void refresh() { guard([&] { if (flush()) reloadPlace(current_.id); }); }
    void newDraft() {
        guard([&] {
            if (!flush()) return;
            display(projects_.createWriting(place_.project, place_.module));
            reading_ = false; filter_->setText(""); updateTitles(); remember(); page(Page::Write);
            title_->setFocus(); title_->selectAll();
        });
    }
    void reorder(int delta) {
        guard([&] { if (!flush()) return; projects_.moveWriting(current_.id,delta); updateTitles(); syncControls(); });
    }
    void moveTo() {
        if (current_.id.empty() || !flush() || (movePanel_ && movePanel_->window())) return;
        const auto id = current_.id;
        movePanel_ = std::make_unique<WritingDialog>(&window_,"Move writing",400);
        auto* form = movePanel_->setContent<ui::Column>();
        form->setSpacing(10);
        form->setMargins({8,0,8,6});
        const ui::LayoutHints full{.fillWidth = true};
        form->addChild<ui::Label>("Destination project");
        auto* projects = form->addChild<WorkCombo>(appearance_);
        projects->setLayoutHints(full);
        const auto choices = projects_.list();
        std::vector<std::string> names;
        int initial = 0;
        for (const auto& p : choices) {
            if (p.id == place_.project) initial = int(names.size());
            names.push_back(p.title);
        }
        projects->setItems(std::move(names));
        projects->setCurrentIndex(initial);
        form->addChild<ui::Label>("Destination module");
        auto* modules = form->addChild<WorkCombo>(appearance_);
        modules->setLayoutHints(full);
        auto* feedback = form->addChild<ui::Label>();
        feedback->setWrap(true);
        auto* actions = form->addChild<ui::Row>();
        actions->setSpacing(8);
        auto* move = actions->addChild<WorkButton>(appearance_,"Move writing");
        actions->addChild<WorkButton>(appearance_,"Cancel")->onClicked = [this]{movePanel_->close();};
        auto refreshModules = [this,choices,projects,modules,move,feedback,id](int i) {
            if (i < 0 || size_t(i) >= choices.size()) return;
            const auto project = choices[i].id;
            auto choices = projects_.modules(project);
            std::erase_if(choices,[](const Module& m){return !m.visible;});
            std::vector<std::string> names;
            int selected = 0;
            for (const auto& m : choices) {
                if (m.key == place_.module) selected = int(names.size());
                names.push_back(m.title);
            }
            modules->setItems(std::move(names));
            modules->setCurrentIndex(selected);
            move->onClicked = [this,choices=std::move(choices),project,modules,feedback,id] {
                try {
                    const auto i = modules->currentIndex();
                    if (i < 0 || size_t(i) >= choices.size() || !flush()) return;
                    const auto& key = choices[i].key;
                    const auto source = projects_.locate(id);
                    if (source.project != project || source.module != key)
                        projects_.relocateWriting(id,project,key);
                    movePanel_->close();
                    place_ = {project,key};
                    filter_->setText("");
                    reloadPlace(id); page(Page::Write); message("Writing moved");
                } catch (const std::exception& e) { feedback->setText(e.what()); }
            };
        };
        projects->onActivated = refreshModules;
        refreshModules(initial);
        movePanel_->show();
    }

    void toggleNavigator() {
        navigator_ = !navigator_;
        preferences_.setValue("Workspace/Navigator",navigator_); preferences_.sync();
        syncControls();
    }
    void toggleFocus() {
        if (!flush()) return;
        if (!fullFocus_) {
            previousFullscreen_ = window_.states().fullScreen;
            previousNavigator_ = navigator_;
            fullFocus_ = true;
            navigator_ = false;
            window_.setFullScreen(true);
        } else {
            fullFocus_ = false;
            navigator_ = previousNavigator_;
            window_.setFullScreen(appliance_ || previousFullscreen_);
            preferences_.setValue("Workspace/Navigator",navigator_); preferences_.sync();
        }
        syncControls();
        if (page_ == Page::Write && !reading_ && !current_.id.empty()) body_->setFocus();
    }

    void setViewStyle(const ViewStyle& s) {
        const auto choose = [](ui::ComboBox* c, std::string value) {
            auto items = c->items();
            auto pos = std::find(items.begin(),items.end(),value);
            if (pos != items.end()) { c->setCurrentIndex(static_cast<int>(pos - items.begin())); return; }
            items.push_back(std::move(value)); c->setItems(std::move(items)); c->setCurrentIndex(int(c->items().size()-1));
        };
        choose(font_,s.font); choose(size_,std::to_string(s.size)); align_->setCurrentIndex(s.alignment);
        body_->setFont(s.font,s.size,400);
        body_->setHorizontalAlignment(static_cast<ui::TextArea::HorizontalAlignment>(s.alignment));
        rendered_->setFontFamily(s.font); rendered_->setFontSize(s.size);
        rendered_->setTextAlignment(static_cast<ui::Label::TextAlignment>(s.alignment));
    }
    void applyViewStyle() {
        guard([&] {
            if (current_.id.empty()) return;
            ViewStyle style{font_->currentText(),std::stoi(size_->currentText()),align_->currentIndex()};
            projects_.setViewStyle(current_.id,style); setViewStyle(style);
        });
    }
    size_t lineStart() const {
        size_t cursor = body_->cursorPosition();
        if (!cursor) return 0;
        auto newline = body_->text().rfind('\n',cursor-1);
        return newline == std::string::npos ? 0 : newline + 1;
    }
    void lineStyle(int index) {
        static const std::vector<std::string> prefixes{"", "# ", "## ", "- ", "> "};
        if (index < 0 || size_t(index) >= prefixes.size()) return;
        const auto start = lineStart();
        const std::string_view line(body_->text().data()+start,body_->text().size()-start);
        size_t existing = 0;
        for (const auto& prefix : prefixes) if (!prefix.empty() && line.starts_with(prefix)) existing = prefix.size();
        body_->select(start,start+existing);
        if (prefixes[index].empty()) body_->eraseSelection();
        else body_->insert(prefixes[index]);
        body_->setFocus();
    }
    void outdent() {
        size_t start = lineStart(), end = start;
        const auto& text = body_->text();
        if (start < text.size() && text[start] == '\t') ++end;
        else while (end < text.size() && text[end] == ' ' && end - start < 4) ++end;
        if (end > start) { body_->select(start,end); body_->eraseSelection(); }
        body_->setFocus();
    }
    void showFind(bool value) {
        findVisible_ = value;
        page(Page::Write);
        if (value) { search_->setFocus(); search_->selectAll(); }
    }
    void openFind() { if (current_.id.empty()) return; reading_ = false; showFind(true); }
    bool findNext() {
        const auto& needle = search_->text();
        if (needle.empty()) { search_->setFocus(); return false; }
        const auto& text = body_->text();
        size_t pos = text.find(needle,body_->cursorPosition());
        if (pos == std::string::npos) pos = text.find(needle);
        if (pos == std::string::npos) { message("No matching text."); return false; }
        body_->select(pos,pos+needle.size());
        updateEmphasis();
        message("Match selected"); return true;
    }
    void replaceMatch() {
        if (search_->text().empty()) return;
        if (body_->selectedText() != search_->text() && !findNext()) return;
        if (replacement_->text().empty()) body_->eraseSelection(); else body_->insert(replacement_->text());
        findNext();
    }
    void buildPreview() {
        // Present the supported emphasis and heading marks. The source always stays editable.
        std::vector<ui::Label::Span> spans;
        std::string_view text(body_->text());
        bool lineStart = true;
        while (!text.empty()) {
            ui::Label::Span run{};
            size_t take = 0;
            if (lineStart && (text.starts_with("# ") || text.starts_with("## "))) {
                text.remove_prefix(text.starts_with("## ") ? 3 : 2);
                take = std::min(text.find('\n'),text.size()); run.weight = 700;
            } else if (text.starts_with("*")) {
                size_t mark = text.starts_with("**") ? 2 : 1;
                size_t end = text.find(text.substr(0,mark),mark);
                if (end != std::string_view::npos && end > mark) {
                    run.text = std::string(text.substr(mark,end-mark));
                    run.weight = mark == 2 ? 700 : 400; run.italic = mark == 1;
                    text.remove_prefix(end+mark); spans.push_back(std::move(run)); lineStart = false; continue;
                }
                take = mark;
            } else if (text.front() == '\n') take = 1;
            else take = std::min(text.find_first_of("*\n"),text.size());
            run.text = std::string(text.substr(0,take)); text.remove_prefix(take);
            lineStart = !run.text.empty() && run.text.back() == '\n';
            spans.push_back(std::move(run));
        }
        rendered_->setSpans(std::move(spans));
    }
    void toggleRead() {
        if (current_.id.empty() || !flush()) return;
        reading_ = !reading_; showFind(false);
        if (reading_) { buildPreview(); preview_->setScrollPosition({}); }
    }

    void importBytes(const fs::path& file, std::string text) {
        if (!flush()) return;
        auto draft = projects_.createWriting(place_.project,place_.module,file.stem().string(),std::move(text));
        display(std::move(draft)); filter_->setText(""); reading_ = false;
        updateTitles(); remember(); page(Page::Write); message("Imported as a new writing");
    }
    void import(const fs::path& file) { importBytes(file,readText(file)); }
    void filePage(Page target) {
        if (!flush() || (target == Page::Export && current_.id.empty())) return;
        if (appliance_) {
            if (target == Page::Import) {
                applianceFiles_.openText([this](const fs::path& name, std::string text) {
                    guard([&] { importBytes(name,normalizeText(std::move(text))); });
                });
            } else {
                applianceFiles_.saveText(exportName(current_.title),body_->text(),
                    [this](const fs::path& name){ message("Exported " + name.filename().string()); });
            }
            return;
        }
        const bool exporting = target == Page::Export;
        fs::path dir = base::paths::userDirectory(base::paths::UserDirectory::Documents);
        path_->setText((dir / (exporting ? exportName(current_.title) : "")).string());
        submit_->setText(exporting ? "Export copy" : "Import writing"); page(target);
    }
    void browse() {
        const bool exporting = page_ == Page::Export;
        chooser_.setMode(exporting ? ui::FileChooser::Mode::SaveFile : ui::FileChooser::Mode::OpenFile);
        chooser_.setTitle(exporting ? "Export Markdown" : "Import a writing");
        chooser_.setCurrentFolder(base::paths::userDirectory(base::paths::UserDirectory::Documents));
        if (exporting) chooser_.setCurrentFile(path_->text());
        chooser_.open();
    }
    void submitFile() {
        guard([&] {
            const fs::path file(path_->text());
            if (!file.is_absolute()) throw std::runtime_error("Enter the full path to a file.");
            if (page_ == Page::Import) { import(file); return; }
            if (page_ != Page::Export || !flush()) return;
            if (fs::exists(file) && !fs::is_regular_file(file)) throw std::runtime_error("Choose a filename.");
            const auto target = fs::weakly_canonical(file);
            const auto dir = fs::weakly_canonical(library_.path().parent_path());
            const auto relative = target.lexically_relative(dir);
            if (relative.empty() || *relative.begin() != "..")
                throw std::runtime_error("Choose a file outside the writing library.");
            auto write = [this, file] {
                guard([&] {
                    if (!base::file::writeAtomically(file.string(), body_->text()))
                        throw std::runtime_error("The file could not be written.");
                    page(Page::Write); message("Exported " + file.filename().string());
                });
            };
            if (!fs::exists(file)) { write(); return; }
            confirm_.setTitle("Replace this file?"); confirm_.setText(file.string());
            confirm_.setConfirmText("Replace"); confirm_.setDestructive(true); confirm_.onAccepted = write; confirm_.show();
        });
    }
    void deleteLocal() {
        if (!flush() || current_.shared || current_.id.empty()) return;
        confirm_.setTitle("Delete this local writing?"); confirm_.setText(displayTitle(current_.title));
        confirm_.setConfirmText("Delete writing"); confirm_.setDestructive(true);
        confirm_.onAccepted = [this, id = current_.id, gen = current_.generation] {
            guard([&] { library_.removeLocal(id,gen); reloadPlace(""); page(Page::Write); });
        };
        confirm_.show();
    }
    void initShortcuts() {
        window_.addShortcut(ui::ControlModifier,'s',[this] { flush(); });
        window_.addShortcut(ui::ControlModifier,'n',[this] { newDraft(); });
        window_.addShortcut(ui::ControlModifier,'l',[this] { toggleNavigator(); });
        window_.addShortcut(ui::ControlModifier,'o',[this] { filePage(Page::Import); });
        window_.addShortcut(ui::ControlModifier,'e',[this] { filePage(Page::Export); });
        window_.addShortcut(ui::ControlModifier,'f',[this] { openFind(); });
        window_.addShortcut(ui::ControlModifier,'b',[this] { if (bold_->isEnabled()) body_->wrap("**"); });
        window_.addShortcut(ui::ControlModifier,'i',[this] { if (italic_->isEnabled()) body_->wrap("*"); });
        window_.addShortcut(ui::NoModifier,ui::key::F1+10,[this] { toggleFocus(); }); // F11
        window_.addShortcut(ui::NoModifier,ui::key::Escape,[this] {
            if (fullFocus_) toggleFocus();
            else if (findVisible_) showFind(false);
            else if (reading_) toggleRead();
            else page(Page::Write);
        });
    }

    ui::Window& window_;
    Library& library_;
    Projects projects_;
    bool appliance_, navigator_=true, fullFocus_=false, previousFullscreen_=false, previousNavigator_=true;
    bool dirty_=false, loading_=false, findVisible_=false, reading_=false;
    Page page_=Page::Write;
    WritingPlace place_;
    Draft current_{};
    std::vector<Project> allProjects_;
    std::vector<Module> modules_;
    std::vector<Entry> writings_;

    WorkspaceSplit* split_ = nullptr;
    ui::FrostedSurface* sidebar_ = nullptr;
    ui::WindowControls* windowControls_ = nullptr;
    ui::HeaderButton* collapse_ = nullptr;

    ui::SidebarSpaceSelector* projectSelector_ = nullptr;

    ui::Label* projectsHeading_ = nullptr;
    ui::Label* settingsHeading_ = nullptr;

    ui::ScrollView* treeScroll_ = nullptr;
    using NavigationKey =
        std::pair<std::string, std::string>;

    bool treeFiltering_ = false;

    std::map<NavigationKey, bool> treeExpansion_;

    std::vector<
        std::pair<NavigationKey, ui::NavigationGroup*>
    > treeGroups_;

    ui::FloatingCanvas* canvas_ = nullptr;
    DocumentSurface* document_ = nullptr;

    ui::FloatingPanel* formatting_ = nullptr;
    ui::FloatingPanel* documentTools_ = nullptr;
    ui::FloatingPanel* workspaceTools_ = nullptr;
    ui::FloatingPanel* searchPanel_ = nullptr;

    Appearance appearance_;
    base::Settings preferences_;
    ui::ComboBox *font_, *size_, *align_, *style_;
    ui::Label *rendered_, *count_, *status_, *location_, *section_;
    ui::ScrollView* preview_;
    ui::TextField *title_, *search_, *replacement_, *filter_, *path_;
    Manuscript* body_;
    WorkButton *focus_, *cloudButton_, *appearanceButton_, *newWriting_, *moduleButton_, *newProject_, *up_, *down_;
    WorkButton *history_, *undo_, *redo_, *bold_, *italic_, *indent_, *outdent_, *find_, *previewButton_, *next_, *replace_, *endFind_;
    WorkButton *emptyNew_, *browse_, *submit_, *back_, *import_, *export_, *move_, *delete_;
    std::unique_ptr<ui::DialogWindow> movePanel_;
    ui::FileChooser chooser_;
    ApplianceFiles applianceFiles_;
    ui::ConfirmDialog confirm_;
    base::Timer saveTimer_;
    ProjectPanel projectPanel_;
    VersionPanel versions_;
    CloudPanel cloud_;
};
} // namespace nordwrite

int main(int argc, char** argv)
{
    bool appliance = nordwrite::product::appliance;
    std::filesystem::path input;
    for (int i=1; i<argc; ++i) {
        const std::string arg(argv[i]);
        if (arg == "--appliance") appliance = true;
        else if (arg == "--import" && i + 1 < argc && input.empty()) input = argv[++i];
        else if (!arg.starts_with('-') && input.empty()) input = arg;
        else { std::cerr << "Usage: nord-write [--appliance] [--import FILE]\n"; return 2; }
    }
    if (appliance && !input.empty()) { std::cerr << "Use Import inside the appliance.\n"; return 2; }
    try {
        nord::ui::Application app(argc,argv);
        app.setApplicationId("org.nordos.write");
        nordwrite::Library library;
        nord::ui::Window window;
        window.setTitle(nordwrite::product::name); window.setMinimumSize({620,480}); window.resize({1200,770});
        auto editor = std::make_unique<nordwrite::Editor>(window,library,appliance);
        auto* workspace = editor.get();
        window.setContentView(std::move(editor));

        window.overlay()->addChild<
            nord::ui::WindowPerimeter>();

        window.show();
        if (appliance) window.setFullScreen(true);
        workspace->start(input);
        int result = app.run();
        return workspace->flush() ? result : 1;
    } catch (const std::exception& error) {
        std::cerr << nordwrite::product::name << ": " << error.what() << '\n'; return 1;
    }
}
