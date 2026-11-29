#include "project_visuals.h"
// SPDX-License-Identifier: BSD-3-Clause
#include "library.h"
#include "product_profile.h"
#include "projects.h"
#include "projectpanel.h"
#include "workspace_controls.h"
#include "emphasis.h"
#include "manuscript_format.h"
#include "visual_edit.h"
#include "visual_style.h"
#include "paragraph_format.h"
#include "list_edit.h"
#include <cstdlib>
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
#include <ui/paper_surface.h>
#include "local_export.h"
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
    bool visualEditingEnabled = false;

    std::optional<InlineStyle> typingStyle;
    size_t typingCaret = 0;

    void resetTypingStyle()
    {
        typingStyle.reset();
    }

    bool pendingTypingStyle() const
    {
        return typingStyle.has_value() &&
               !hasSelection() &&
               cursorPosition() == typingCaret;
    }

    void enableVisualEditing()
    {
        visualEditingEnabled = true;

        setEditHandler(
            [this](std::string_view source,
               size_t start,
               size_t end,
               std::string_view value)
                -> std::optional<EditPlan>
            {
                const bool pending =
                    typingStyle &&
                    start == end &&
                    start == typingCaret;

                std::optional<VisualEditPlan> plan;

                if (start == end &&
                    value == "\n" &&
                    caretInsideList(source, start)) {

                    plan = planListReturn(
                        source, start);
                } else {
                    plan = planStyledInput(
                        source, start, end, value,
                        pending
                            ? typingStyle
                            : std::optional<InlineStyle>{});
                }

                if (!plan)
                    return {};

                if (pending)
                    typingCaret = plan->cursor;
                else
                    resetTypingStyle();

                return EditPlan{
                    std::move(plan->source),
                    plan->cursor
                };
            });

        setProjectionMode(
            ProjectionMode::ConcealAllEditable);
    }

    void insert(const std::string& text)
    {
        if (visualEditingEnabled) {
            const auto [begin, end] =
                selectionRange();

            replaceSourceRange(begin, end, text);
            return;
        }

        ui::TextInputEvent event;
        event.commit = text;
        textInput(event);
    }

    std::pair<size_t,size_t> selectionRange() const
    {
        return ui::TextArea::selectionRange();
    }

    bool marked(size_t width) const
    {
        const auto [begin, end] =
            selectionRange();

        if (visualEditingEnabled) {
            if (pendingTypingStyle())
                return inlineStyleEnabled(
                    *typingStyle, width);

            return selectionHasStyle(
                text(), begin, end, width);
        }

        return surroundingMark(
            text(), begin, end, width).has_value();
    }

    void wrap(const std::string& mark)
    {
        toggleInlineStyle(mark.size());
    }

    void toggleInlineStyle(size_t kind)
    {
        if (kind < 1 || kind > 6)
            return;
        if (visualEditingEnabled) {
            if (isReadOnly())
                return;

            const auto [begin, end] =
                selectionRange();

            if (begin == end) {
                InlineStyle style =
                    pendingTypingStyle()
                        ? *typingStyle
                        : styleAtCaret(text(), begin);

                setInlineStyle(
                    style, kind,
                    !inlineStyleEnabled(style, kind));

                typingStyle = style;
                typingCaret = begin;

                setFocus();

                if (onCaretChanged)
                    onCaretChanged();

                return;
            }

            resetTypingStyle();

            auto plan = planStyledSelection(
                text(), begin, end, kind);

            if (!plan) {
                if (onEditRejected)
                    onEditRejected();

                return;
            }

            replaceSourceRange(
                0, text().size(), plan->source);

            select(plan->start, plan->end);

            setFocus();

            if (onCaretChanged)
                onCaretChanged();

            return;
        }

        const auto [begin,end]=selectionRange();
        if (kind > 2)
            return;

        const std::string mark(kind, '*');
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
        bool used = ui::TextArea::keyPress(e);

        if (typingStyle && !pendingTypingStyle())
            resetTypingStyle();

        if (onCaretChanged)
            onCaretChanged();

        return used;
    }
    void pointerPress(const ui::PointerEvent& e) override {
        resetTypingStyle();

        ui::TextArea::pointerPress(e);

        if (onCaretChanged)
            onCaretChanged();
    }
    void pointerRelease(const ui::PointerEvent& e) override {
        ui::TextArea::pointerRelease(e); if (onCaretChanged) onCaretChanged();
    }
    void eraseSelection()
    {
        if (visualEditingEnabled) {
            const auto [begin, end] =
                selectionRange();

            replaceSourceRange(begin, end, {});
            return;
        }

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

class WorkspaceScrollView final : public ui::ScrollView {
public:
    void restorePosition(double y)
    {
        pending_ = std::isfinite(y)
            ? std::max(0., y) : 0.;

        requestLayout();
    }

    double rememberedPosition() const
    {
        return pending_.value_or(scrollPosition().y);
    }

protected:
    void layout() override
    {
        ui::ScrollView::layout();

        if (pending_ &&
            geometry().width > 0 &&
            geometry().height > 0) {

            const double position = *pending_;
            pending_.reset();

            setScrollPosition({0., position});
        }
    }

private:
    std::optional<double> pending_;
};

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
          applianceFiles_(window, appearance_),
          localExport_(window, appearance_,
              NORD_WRITE_USER_API_EXECUTABLE),
          confirm_(&window, "Delete writing?"), projectPanel_(window, appearance_, projects_,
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
        paragraphButton_ = button(
            "Normal paragraph", [this] {
                applyParagraphStyle(
                    BlockKind::Paragraph);
            });

        headingButton_ = button(
            "Heading 1", [this] {
                applyParagraphStyle(
                    BlockKind::Heading);
            });

        subheadingButton_ = button(
            "Heading 2", [this] {
                applyParagraphStyle(
                    BlockKind::Subheading);
            });

        quoteButton_ = button(
            "Block quotation", [this] {
                applyParagraphStyle(
                    BlockKind::Quote);
            });

        bulletButton_ = button(
            "Bulleted list", [this] {
                applyParagraphStyle(
                    BlockKind::ListItem);
            });

        numberedButton_ = button(
            "Numbered list", [this] {
                applyParagraphStyle(
                    BlockKind::OrderedListItem);
            });

        for (auto* control : {
                paragraphButton_,
                headingButton_,
                subheadingButton_,
                quoteButton_,
                bulletButton_,
                numberedButton_
            }) {
            control->setSymbolOnly(true);
        }
        font_ = combo({"Lora", "Liberation Serif", "Liberation Sans", "Liberation Mono", "DejaVu Serif"}, "Writing view font",
                      [this](int) { applyViewStyle(); });
        size_ = combo({"14","16","18","20","22","24","28","32"}, "Writing view font size",
                      [this](int) { applyViewStyle(); });
        bold_ = button("Bold", [this] { body_->wrap("**"); });
        italic_ = button("Italic", [this] { body_->wrap("*"); });

        underline_ = button("Underline", [this] {
            body_->toggleInlineStyle(UnderlineStyle);
        });

        strike_ = button("Strikethrough", [this] {
            body_->toggleInlineStyle(StrikethroughStyle);
        });

        underline_->setToolTip("Underline (Ctrl+U)");
        strike_->setToolTip("Strikethrough (Ctrl+Shift+X)");

        superscript_ = button("Superscript", [this] {
            body_->toggleInlineStyle(
                SuperscriptStyle);
        });

        subscript_ = button("Subscript", [this] {
            body_->toggleInlineStyle(
                SubscriptStyle);
        });
        align_ = combo({"Left", "Center", "Right"}, "Writing view alignment", [this](int) { applyViewStyle(); });
        lineSpacing_ = combo(
            {"Line 100%", "Line 115%", "Line 135%",
             "Line 150%", "Line 175%", "Line 200%"},
            "Line spacing",
            [this](int) { applyViewStyle(); });

        paragraphSpacing_ = combo(
            {"Gap 0%", "Gap 25%", "Gap 50%", "Gap 100%"},
            "Paragraph spacing",
            [this](int) { applyViewStyle(); });

        indent_ = button("Indent", [this] { body_->prefixLine("    "); });
        outdent_ = button("Outdent", [this] { outdent(); });
        find_ = button("Find / Replace", [this] { openFind(); });
        history_ = button("Versions", [this] { if (flush() && !current_.id.empty()) versions_.show(current_.id); });
        previewButton_ = button("Read", [this] { toggleRead(); });
        for (auto* key : {undo_,redo_,bold_,italic_,underline_,strike_,
            superscript_,subscript_,indent_,outdent_}) key->setSymbolOnly(true);
        for (auto* control : {font_, size_, align_})
            control->setName(
                control == font_ ? "Font" :
                control == size_ ? "Size" :
                "Alignment");

        title_ = addChild<ui::TextField>();
        title_->setPlaceholder("Untitled writing");
        title_->setFrameVisible(false);
        title_->setCaretWidth(2.);
        title_->setFontFamily("Lora");
        title_->setFontSize(32);
        title_->setFontWeight(600);
        title_->setTextMargins(4., 4.);
        title_->onTextChanged = [this] { changed(); };
        title_->onAccepted = [this] { body_->setFocus(); };
        body_ = addChild<Manuscript>();

        body_->setStyleProvider(
            [](std::string_view text) {
                std::vector<ui::TextArea::StyleSpan> styles;

                for (const auto& run :
                     parseManuscript(text)) {

                    if (run.marker) {
                        // Keep list markers visible for now.
                        if (!(run.blockMarker &&
                              isListBlock(run.block))) {
                            styles.push_back({
                                run.start,
                                run.end,
                                0,
                                false,
                                true
                            });
                        }

                        continue;
                    }

                    if (run.bold ||
                        run.italic ||
                        run.underline ||
                        run.strikethrough ||
                        run.script != 0) {
                        styles.push_back({
                            run.start,
                            run.end,
                            blockFontWeight(
                                run.block, run.bold),
                            run.italic,
                            false,
                            blockFontScale(run.block) *
                                scriptSizeMultiplier(
                                    run.script),
                            run.underline,
                            run.strikethrough,
                            scriptBaselineShift(
                                run.script)
                        });
                    }
                }

                return styles;
            });
        body_->setName("Manuscript");

        const char* visual =
            std::getenv("NORD_WRITE_VISUAL_EDIT");

        if (!visual ||
            std::string_view(visual) != "0") {

            body_->enableVisualEditing();

            body_->onEditRejected = [this] {
                message(
                    "This formatting edit is not yet supported.");
            };
        }
        body_->setFont("Lora", 22, 400);
        body_->setFrameVisible(false);
        body_->setLineHeightMultiplier(1.35);
        body_->setCaretWidth(1.8);
        body_->setPadding({4., 4., 4., 4.});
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
        section_->setFontFamily("Lora");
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
        window_.onCloseRequested = [this] {
            if (localExport_.isBusy()) {
                message("A document access request is pending.");
                return;
            }

            if (flush()) {
                remember();
                ui::Application::instance()->quit();
            }
        };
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
            sidebar_->addChild<WorkspaceScrollView>();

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
            ui::PaperStyle paper;

            paper.stock = ui::PaperStock::Manuscript;
            paper.color = appearance_.paper();
            paper.texture = 1.;
            paper.cornerRadius = 0.;
            paper.thickness = 0.;
            paper.shadow = false;
            paper.edge = false;

            ui::paintPaperSurface(
                p,
                document_->localRect(),
                paper);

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

        auto item = [&](auto* parent,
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

        formatting_->enableAdaptiveContent(320., 420.);

        auto* edits = formatting_->addControlGroup();

        item(edits, undo_, 34.);
        item(edits, redo_, 34.);

        auto* characters =
            formatting_->addControlGroup();

        item(characters, bold_, 34.);
        item(characters, italic_, 34.);
        item(characters, underline_, 34.);
        item(characters, strike_, 34.);
        item(characters, superscript_, 34.);
        item(characters, subscript_, 34.);

        auto* typography = formatting_->addControlGroup();

        item(typography, font_, 155.);
        item(typography, size_, 68.);

        auto* paragraph = formatting_->addControlGroup();

        item(paragraph, paragraphButton_, 34.);
        item(paragraph, headingButton_, 34.);
        item(paragraph, subheadingButton_, 34.);
        item(paragraph, quoteButton_, 34.);
        item(paragraph, bulletButton_, 34.);
        item(paragraph, numberedButton_, 34.);

        auto* alignment =
            formatting_->addControlGroup();

        item(alignment, align_, 93.);
        item(alignment, outdent_, 34.);
        item(alignment, indent_, 34.);

        auto* rhythm = formatting_->addControlGroup();

        item(rhythm, lineSpacing_, 116.);
        item(rhythm, paragraphSpacing_, 107.);

        formatting_->setCollapsed(true);

        // Document-level commands.

        documentTools_ = canvas_->addCollapsiblePanel(
            ui::FloatingAnchor::TopRight,
            "Document");

        documentTools_->enableAdaptiveContent(
            280., 420.);

        auto* documentTools =
            documentTools_->addControlGroup();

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

        workspaceTools_->enableAdaptiveContent(
            280., 420.);

        auto* workspace =
            workspaceTools_->addControlGroup();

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

        const auto& theme = ui::Theme::current();

        const auto pigments = ui::softGlassColors(
            theme.palette.value_or(
                ui::SoftGlassPalette::Boreal),
            theme.darkMode);

        const auto ink = appearance_.paperInk();

        const auto highlighter =
            pigments.emission.withAlpha(
                theme.darkMode ? .26 : .40);

        if (theme.reduceTransparency) {
            body_->setSelectionColors(
                theme.highlight, theme.highlightedText);

            title_->setSelectionColors(
                theme.highlight, theme.highlightedText);
        } else {
            body_->setSelectionColors(
                highlighter, ink);

            title_->setSelectionColors(
                highlighter, ink);
        }

        refreshProjectSelector();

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
    void updateParagraphControls()
    {
        std::optional<BlockKind> kind;

        if (!current_.id.empty()) {
            const auto [start, end] =
                body_->selectionRange();

            kind = selectedParagraphKind(
                body_->text(), start, end);
        }

        paragraphButton_->setSelected(
            kind == BlockKind::Paragraph);

        headingButton_->setSelected(
            kind == BlockKind::Heading);

        subheadingButton_->setSelected(
            kind == BlockKind::Subheading);

        quoteButton_->setSelected(
            kind == BlockKind::Quote);

        bulletButton_->setSelected(
            kind == BlockKind::ListItem);

        numberedButton_->setSelected(
            kind == BlockKind::OrderedListItem);
    }

    void updateEmphasis() {
        if (loading_ || current_.id.empty()) return;
        updateParagraphControls();

        bold_->setSelected(body_->marked(2));
        italic_->setSelected(body_->marked(1));

        underline_->setSelected(
            body_->visualEditingEnabled &&
            body_->marked(UnderlineStyle));

        strike_->setSelected(
            body_->visualEditingEnabled &&
            body_->marked(StrikethroughStyle));

        superscript_->setSelected(
            body_->visualEditingEnabled &&
            body_->marked(SuperscriptStyle));

        subscript_->setSelected(
            body_->visualEditingEnabled &&
            body_->marked(SubscriptStyle));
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
            body_->resetTypingStyle();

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
        if (current_.id.empty()) {
            bold_->setSelected(false);
            italic_->setSelected(false);
            underline_->setSelected(false);
            strike_->setSelected(false);
            superscript_->setSelected(false);
            subscript_->setSelected(false);
            updateParagraphControls();
        }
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
        for (ui::View* v : std::vector<ui::View*>{undo_,redo_,bold_,italic_,indent_,outdent_,find_,
            paragraphButton_,headingButton_,
            subheadingButton_,quoteButton_,bulletButton_,numberedButton_}) v->setEnabled(editing);

        underline_->setEnabled(
            editing && body_->visualEditingEnabled);

        strike_->setEnabled(
            editing && body_->visualEditingEnabled);

        superscript_->setEnabled(
            editing && body_->visualEditingEnabled);

        subscript_->setEnabled(
            editing && body_->visualEditingEnabled);
        for (ui::View* v : std::vector<ui::View*>{font_,size_,align_,lineSpacing_,
                     paragraphSpacing_,previewButton_}) v->setEnabled(hasWriting && write);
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

    static std::string workspaceKey(
        const std::string& project,
        const std::string& property)
    {
        return "ProjectWorkspaces/" +
            project + "/" + property;
    }

    void rememberNavigation()
    {
        // Filtered navigation is temporary and must
        // never replace a project's normal workspace.
        if (treeProject_.empty() || treeFiltering_)
            return;

        preferences_.setValue(
            workspaceKey(treeProject_, "Scroll"),
            treeScroll_->rememberedPosition());

        for (const auto& [key, group] : treeGroups_) {
            preferences_.setValue(
                workspaceKey(
                    key.first,
                    "Expanded/" + key.second),
                group->isExpanded());
        }
    }

    void remember()
    {
        rememberNavigation();

        preferences_.setValue(
            "Workspace/Project", place_.project);

        preferences_.setValue(
            "Workspace/Module", place_.module);

        preferences_.setValue(
            "Workspace/Writing", current_.id);

        if (!place_.project.empty()) {
            preferences_.setValue(
                workspaceKey(place_.project, "Module"),
                place_.module);

            preferences_.setValue(
                workspaceKey(place_.project, "Writing"),
                current_.id);
        }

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

        rememberNavigation();

        const auto query =
            base::strings::toAsciiLower(filter_->text());

        const bool filtering = !query.empty();

        auto tree = std::make_unique<NavigationTree>();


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

            const bool expanded = filtering ||
                preferences_.boolValue(
                    workspaceKey(
                        place_.project,
                        "Expanded/" + module.key),
                    activeModule);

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

        if (!filtering) {
            for (const auto& [key, group] : newGroups) {
                const auto preference = workspaceKey(
                    key.first,
                    "Expanded/" + key.second);

                if (preferences_.contains(preference))
                    group->setExpanded(
                        preferences_.boolValue(preference));
            }
        }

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

        const double scroll = filtering
            ? 0.
            : preferences_.doubleValue(
                workspaceKey(place_.project, "Scroll"));

        treeScroll_->setContentView(std::move(tree));

        treeGroups_ = std::move(newGroups);
        treeFiltering_ = filtering;
        treeProject_ = place_.project;

        treeScroll_->restorePosition(scroll);
    }

    void reloadPlace(std::string wanted) {
        allProjects_ = projects_.list();
        if (allProjects_.empty()) throw std::runtime_error("No writing projects are available.");
        auto project = std::find_if(allProjects_.begin(),allProjects_.end(),[&](auto& p){return p.id == place_.project;});
        if (project == allProjects_.end()) project = allProjects_.begin();
        place_.project = project->id;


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

        appearance_.setProjectPalette(
            projectPalette(project->appearance.accent));

        updateTitles(); syncControls(); remember();

        // Reflect the successfully loaded project.
        projectsHeading_->setText(project->title);
        projectsHeading_->setToolTip(
            project->title + " / " + project->kind);

        refreshProjectSelector();
    }

    void refreshProjectSelector()
    {
        std::vector<ui::SidebarSpaceSelector::Space> spaces;

        for (const auto& item : allProjects_) {
            spaces.push_back({
                item.id,
                item.title,
                projectIcon(item.kind, item.appearance),
                projectPalette(item.appearance.accent)
                    .value_or(appearance_.defaultPalette())
            });
        }

        projectSelector_->setSpaces(std::move(spaces));
        projectSelector_->setCurrentSpace(place_.project);
    }
    void switchPlace(WritingPlace place)
    {
        guard([&] {
            if (!flush()) {
                reloadSelectorsAfterFailedSave();
                return;
            }

            remember();

            std::string wanted;

            if (place.module.empty()) {
                place.module = preferences_.stringValue(
                    workspaceKey(place.project, "Module"));

                wanted = preferences_.stringValue(
                    workspaceKey(place.project, "Writing"));
            }

            if (place.project == place_.project &&
                place.module == place_.module) {

                wanted = current_.id;
            }

            filter_->setText("");

            place_ = std::move(place);

            reloadPlace(wanted);

            page(Page::Write);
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
                    remember();

                    if (source.project != project || source.module != key)
                        projects_.relocateWriting(id,project,key);
                    movePanel_->close();
                    filter_->setText("");
                    place_ = {project,key};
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
        choose(lineSpacing_,
            "Line " + std::to_string(s.lineSpacing) + "%");

        choose(paragraphSpacing_,
            "Gap " + std::to_string(s.paragraphSpacing) + "%");

        body_->setLineHeightMultiplier(
            s.lineSpacing / 100.);

        body_->setParagraphSpacing(
            s.paragraphSpacing / 100.);

        rendered_->setLineHeightMultiplier(
            s.lineSpacing / 100.);

        rendered_->setParagraphSpacing(
            s.paragraphSpacing / 100.);

        title_->setFontFamily(s.font);

        body_->setFont(s.font,s.size,400);
        body_->setHorizontalAlignment(static_cast<ui::TextArea::HorizontalAlignment>(s.alignment));
        rendered_->setFontFamily(s.font); rendered_->setFontSize(s.size);
        rendered_->setTextAlignment(static_cast<ui::Label::TextAlignment>(s.alignment));
    }
    void applyViewStyle() {
        guard([&] {
            if (current_.id.empty()) return;
            ViewStyle style{
                font_->currentText(),
                std::stoi(size_->currentText()),
                align_->currentIndex(),
                std::stoi(
                    lineSpacing_->currentText().substr(5)),
                std::stoi(
                    paragraphSpacing_->currentText().substr(4))
            };
            projects_.setViewStyle(current_.id,style); setViewStyle(style);
        });
    }
    size_t lineStart() const {
        size_t cursor = body_->cursorPosition();
        if (!cursor) return 0;
        auto newline = body_->text().rfind('\n',cursor-1);
        return newline == std::string::npos ? 0 : newline + 1;
    }

    void applyParagraphStyle(BlockKind kind)
    {
        if (body_->isReadOnly() ||
            current_.id.empty())
            return;

        const auto [start, end] =
            body_->selectionRange();

        auto plan = planListParagraphStyle(
            body_->text(), start, end, kind);

        if (!plan) {
            message("Unable to apply paragraph style.");
            return;
        }

        body_->resetTypingStyle();

        if (plan->source != body_->text()) {
            body_->replaceSourceRange(
                0,
                body_->text().size(),
                plan->source);
        }

        body_->select(plan->start, plan->end);
        body_->setFocus();

        updateEmphasis();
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
    void openFind() {
        if (body_->visualEditingEnabled) {
            message("Visual Find / Replace is not yet available.");
            return;
        }

        if (current_.id.empty()) return;
        reading_ = false;
        showFind(true);
    }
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
        std::vector<ui::Label::Span> spans;
        const std::string_view text(body_->text());

        for (const auto& run : parseManuscript(text)) {
            ui::Label::Span span{};

            if (run.marker) {
                if (run.blockMarker &&
                    run.block == BlockKind::ListItem) {
                    span.text = "• ";
                    spans.push_back(std::move(span));
                }

                continue;
            }

            span.text = std::string(
                text.substr(
                    run.start, run.end - run.start));

            span.weight = blockFontWeight(
                run.block, run.bold);

            span.italic = run.italic;
            span.underline = run.underline;
            span.strikethrough = run.strikethrough;
            span.fontScale =
                blockFontScale(run.block) *
                scriptSizeMultiplier(run.script);

            span.baselineShift =
                scriptBaselineShift(run.script);

            spans.push_back(std::move(span));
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
    void filePage(Page target)
    {
        if (!flush()) return;

        if (target == Page::Export) {
            if (current_.id.empty()) return;

            const auto name = exportName(current_.title);
            const auto text = body_->text();

            std::function<void()> removable;

            if (appliance_) {
                removable = [this, name, text] {
                    applianceFiles_.saveText(
                        name, text,
                        [this](const fs::path& saved) {
                            message(
                                "Exported " +
                                saved.filename().string());
                        });
                };
            }

            localExport_.show(
                name, text,
                [this](const std::string& saved) {
                    message("Exported " + saved);
                },
                std::move(removable));

            return;
        }

        if (target != Page::Import) return;

        if (appliance_) {
            applianceFiles_.openText(
                [this](const fs::path& name,
                       std::string text) {
                    guard([&] {
                        importBytes(
                            name,
                            normalizeText(std::move(text)));
                    });
                });

            return;
        }

        path_->setText(
            base::paths::userDirectory(
                base::paths::UserDirectory::Documents));

        submit_->setText("Import writing");

        page(Page::Import);
    }

    void browse()
    {
        if (page_ != Page::Import) return;

        chooser_.setMode(ui::FileChooser::Mode::OpenFile);
        chooser_.setTitle("Import a writing");
        chooser_.setCurrentFolder(
            base::paths::userDirectory(
                base::paths::UserDirectory::Documents));

        chooser_.open();
    }

    void submitFile()
    {
        guard([&] {
            if (page_ != Page::Import) return;

            const fs::path file(path_->text());

            if (!file.is_absolute())
                throw std::runtime_error(
                    "Enter the full path to a file.");

            import(file);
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

        window_.addShortcut(
            ui::ControlModifier, 'u', [this] {
                if (underline_->isEnabled())
                    body_->toggleInlineStyle(
                        UnderlineStyle);
            });

        window_.addShortcut(
            ui::ControlModifier | ui::ShiftModifier,
            'x', [this] {
                if (strike_->isEnabled())
                    body_->toggleInlineStyle(
                        StrikethroughStyle);
            });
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

    WorkspaceScrollView* treeScroll_ = nullptr;

    std::string treeProject_;
    using NavigationKey =
        std::pair<std::string, std::string>;

    bool treeFiltering_ = false;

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
    ui::ComboBox *font_, *size_, *align_;

    WorkButton *paragraphButton_,
               *headingButton_,
               *subheadingButton_,
               *quoteButton_,
               *bulletButton_,
               *numberedButton_;
    ui::ComboBox *lineSpacing_, *paragraphSpacing_;
    ui::Label *rendered_, *count_, *status_, *location_, *section_;
    ui::ScrollView* preview_;
    ui::TextField *title_, *search_, *replacement_, *filter_, *path_;
    Manuscript* body_;
    WorkButton *focus_, *cloudButton_, *appearanceButton_, *newWriting_, *moduleButton_, *newProject_, *up_, *down_;
    WorkButton *history_, *undo_, *redo_, *bold_, *italic_, *underline_, *strike_, *superscript_, *subscript_, *indent_, *outdent_, *find_, *previewButton_, *next_, *replace_, *endFind_;
    WorkButton *emptyNew_, *browse_, *submit_, *back_, *import_, *export_, *move_, *delete_;
    std::unique_ptr<ui::DialogWindow> movePanel_;
    ui::FileChooser chooser_;
    ApplianceFiles applianceFiles_;
    LocalExport localExport_;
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
