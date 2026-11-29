#pragma once

#include "visual_edit.h"

namespace nordwrite {

struct InlineStyle {
    bool bold = false;
    bool italic = false;
    bool underline = false;
    bool strikethrough = false;
    int script = 0;
};

inline constexpr size_t UnderlineStyle = 3;
inline constexpr size_t StrikethroughStyle = 4;
inline constexpr size_t SuperscriptStyle = 5;
inline constexpr size_t SubscriptStyle = 6;

template<typename Style>
inline bool inlineStyleEnabled(
    const Style& style, size_t kind)
{
    switch (kind) {
    case 1: return style.italic;
    case 2: return style.bold;
    case UnderlineStyle: return style.underline;
    case StrikethroughStyle: return style.strikethrough;
    case SuperscriptStyle: return style.script == 1;
    case SubscriptStyle: return style.script == -1;
    default: return false;
    }
}

template<typename Style>
inline void setInlineStyle(
    Style& style, size_t kind, bool enabled)
{
    switch (kind) {
    case 1: style.italic = enabled; break;
    case 2: style.bold = enabled; break;
    case UnderlineStyle:
        style.underline = enabled;
        break;
    case StrikethroughStyle:
        style.strikethrough = enabled;
        break;

    case SuperscriptStyle:
        if (enabled)
            style.script = 1;
        else if (style.script == 1)
            style.script = 0;
        break;

    case SubscriptStyle:
        if (enabled)
            style.script = -1;
        else if (style.script == -1)
            style.script = 0;
        break;
    }
}

inline InlineStyle styleAtCaret(
    std::string_view source,
    size_t caret)
{
    const auto visible =
        projectVisualBytes(source);

    const size_t at =
        visualOffset(visible, caret);

    if (at > 0) {
        const auto& previous = visible[at - 1];

        if (previous.source + 1 == caret &&
            previous.value != '\n')
            return {
                previous.bold,
                previous.italic,
                previous.underline,
                previous.strikethrough,
                previous.script
            };
    }

    if (at < visible.size()) {
        const auto& next = visible[at];

        if (next.source == caret &&
            next.value != '\n')
            return {
                next.bold,
                next.italic,
                next.underline,
                next.strikethrough,
                next.script
            };
    }

    return {};
}

inline bool selectionHasStyle(
    std::string_view source,
    size_t start,
    size_t end,
    size_t width)
{
    if (start == end) {
        const auto style =
            styleAtCaret(source, start);

        return inlineStyleEnabled(style, width);
    }

    bool found = false;

    for (const auto& byte :
         projectVisualBytes(source)) {

        if (byte.source < start ||
            byte.source >= end ||
            byte.value == '\n')
            continue;

        found = true;

        if (!inlineStyleEnabled(byte, width))
            return false;
    }

    return found;
}

// Preserve paragraph-level formatting independently
// from inline character formatting.

inline std::string paragraphPrefix(
    std::string_view line)
{
    for (const auto& run : parseManuscript(line)) {
        if (run.blockMarker && run.start == 0)
            return std::string(
                line.substr(0, run.end));
    }

    return {};
}

inline size_t visiblePrefixLength(
    std::string_view prefix)
{
    return listPrefix(prefix) ? prefix.size() : 0;
}

// Serialize one paragraph from styled character runs.
// Validate the result against the desired visual model.

inline std::optional<std::string> serializeStyledLine(
    std::string_view original,
    const std::vector<VisualByte>& desired)
{
    const auto prefix = paragraphPrefix(original);

    const bool heading =
        prefix == "# " || prefix == "## ";

    const bool quote = prefix == "> ";

    const size_t skip =
        visiblePrefixLength(prefix);

    if (desired.size() < skip)
        return {};

    const auto valid =
        [&](const std::string& candidate) {
            const auto actual =
                projectVisualBytes(candidate);

            if (actual.size() != desired.size())
                return false;

            for (size_t i = 0;
                 i < desired.size(); ++i) {

                if (!sameVisualByte(
                        actual[i], desired[i]))
                    return false;
            }

            return true;
        };

    for (bool html : {false, true}) {
        std::string result = prefix;

        size_t i = skip;

        while (i < desired.size()) {
            const bool bold =
                desired[i].bold && !heading;

            const bool italic =
                desired[i].italic && !quote;

            const bool underline =
                desired[i].underline;

            const bool strike =
                desired[i].strikethrough;

            const int script =
                desired[i].script;

            size_t end = i + 1;

            while (end < desired.size() &&
                   (desired[end].bold && !heading)
                       == bold &&
                   (desired[end].italic && !quote)
                       == italic &&
                   desired[end].underline ==
                       underline &&
                   desired[end].strikethrough ==
                       strike &&
                   desired[end].script == script)
                ++end;

            std::string open, close;

            if (html || underline || strike || script != 0) {
                if (bold) {
                    open += "<strong>";
                    close = "</strong>" + close;
                }

                if (italic) {
                    open += "<em>";
                    close = "</em>" + close;
                }

                if (underline) {
                    open += "<u>";
                    close = "</u>" + close;
                }

                if (strike) {
                    open += "<s>";
                    close = "</s>" + close;
                }

                if (script == 1) {
                    open += "<sup>";
                    close = "</sup>" + close;
                } else if (script == -1) {
                    open += "<sub>";
                    close = "</sub>" + close;
                }
            } else {
                open = std::string(
                    (bold ? 2 : 0) +
                    (italic ? 1 : 0), '*');

                close = open;
            }

            result += open;

            for (size_t j = i; j < end; ++j)
                result += desired[j].value;

            result += close;
            i = end;
        }

        if (valid(result))
            return result;
    }

    return {};
}

// Apply or remove a style over selected characters.
// Unselected characters retain their original styles.

inline std::optional<VisualFormatPlan>
planStyledSelection(
    std::string_view source,
    size_t start,
    size_t end,
    size_t width)
{
    if (start >= end ||
        end > source.size() ||
        (width < 1 || width > 6))
        return {};

    const auto before =
        projectVisualBytes(source);

    const size_t begin =
        visualOffset(before, start);

    const size_t finish =
        visualOffset(before, end);

    if (begin >= finish ||
        !utf8Boundary(before, begin) ||
        !utf8Boundary(before, finish))
        return {};

    const bool remove =
        selectionHasStyle(source, start, end, width);

    std::string candidate;

    for (size_t lineStart = 0;
         lineStart <= source.size();) {

        const size_t lineEnd = std::min(
            source.find('\n', lineStart),
            source.size());

        const auto line = source.substr(
            lineStart, lineEnd - lineStart);

        if (start < lineEnd && end > lineStart) {
            auto desired = projectVisualBytes(line);

            const size_t skip =
                visiblePrefixLength(
                    paragraphPrefix(line));

            for (size_t i = skip;
                 i < desired.size(); ++i) {

                auto& byte = desired[i];

                const size_t offset =
                    lineStart + byte.source;

                if (offset < start || offset >= end)
                    continue;

                setInlineStyle(
                    byte, width, !remove);
            }

            auto encoded =
                serializeStyledLine(line, desired);

            if (!encoded)
                return {};

            candidate += *encoded;
        } else {
            candidate += line;
        }

        if (lineEnd == source.size())
            break;

        candidate += '\n';

        lineStart = lineEnd + 1;
    }

    const auto after =
        projectVisualBytes(candidate);

    if (after.size() != before.size())
        return {};

    for (size_t i = 0; i < before.size(); ++i) {
        if (before[i].value != after[i].value ||
            before[i].block != after[i].block)
            return {};

        if (i < begin || i >= finish) {
            if (!sameVisualByte(before[i], after[i]))
                return {};
        }
    }

    return VisualFormatPlan{
        std::move(candidate),
        after[begin].source,
        after[finish - 1].source + 1
    };
}

// Replace visible text using an explicit typing style.
// Also serves as a normalization fallback for edits
// that the original source planner cannot represent.

inline std::optional<VisualEditPlan>
planStyledInput(
    std::string_view source,
    size_t start,
    size_t end,
    std::string_view value,
    std::optional<InlineStyle> style = {})
{
    if (start > end || end > source.size())
        return {};

    if (!style) {
        if (auto plan = planVisualSourceEdit(
                source, start, end, value))
            return plan;
    }

    const size_t previous = start
        ? source.rfind('\n', start - 1)
        : std::string_view::npos;

    const size_t lineStart =
        previous == std::string_view::npos
            ? 0 : previous + 1;

    const size_t lineEnd = std::min(
        source.find('\n', end), source.size());

    if (source.substr(
            lineStart,
            lineEnd - lineStart).find('\n')
                != std::string_view::npos)
        return {};

    const auto line = source.substr(
        lineStart, lineEnd - lineStart);

    auto desired = projectVisualBytes(line);

    const size_t begin =
        visualOffset(desired, start - lineStart);

    const size_t finish =
        visualOffset(desired, end - lineStart);

    const auto prefix = paragraphPrefix(line);

    if (begin < visiblePrefixLength(prefix) ||
        !utf8Boundary(desired, begin) ||
        !utf8Boundary(desired, finish))
        return {};

    InlineStyle typing = style.value_or(
        styleAtCaret(source, start));

    BlockKind block = BlockKind::Paragraph;

    if (!desired.empty())
        block = desired.front().block;
    else if (prefix == "# ")
        block = BlockKind::Heading;
    else if (prefix == "## ")
        block = BlockKind::Subheading;
    else if (prefix == "> ")
        block = BlockKind::Quote;

    std::vector<VisualByte> inserted;

    for (char c : value)
        inserted.push_back({
            c, 0, block,
            typing.bold ||
                block == BlockKind::Heading ||
                block == BlockKind::Subheading,
            typing.italic ||
                block == BlockKind::Quote,
            typing.underline,
            typing.strikethrough,
            typing.script
        });

    desired.erase(
        desired.begin() + begin,
        desired.begin() + finish);

    desired.insert(
        desired.begin() + begin,
        inserted.begin(), inserted.end());

    std::string encoded;

    if (value.find('\n') ==
        std::string_view::npos) {

        auto result =
            serializeStyledLine(line, desired);

        if (!result)
            return {};

        encoded = std::move(*result);
    } else {
        // Plain paragraph splitting, including
        // paragraphs containing inline emphasis.

        if (!prefix.empty())
            return {};

        std::vector<VisualByte> part;

        for (const auto& byte : desired) {
            if (byte.value == '\n') {
                auto result =
                    serializeStyledLine("", part);

                if (!result)
                    return {};

                encoded += *result;
                encoded += '\n';

                part.clear();
            } else {
                part.push_back(byte);
            }
        }

        auto result =
            serializeStyledLine("", part);

        if (!result)
            return {};

        encoded += *result;
    }

    const auto after =
        projectVisualBytes(encoded);

    const size_t caret = begin + value.size();

    if (caret > after.size())
        return {};

    const size_t newCaret = caret
        ? after[caret - 1].source + 1
        : after.empty()
            ? 0 : after.front().source;

    std::string candidate(source);

    candidate.replace(
        lineStart,
        lineEnd - lineStart,
        encoded);

    return VisualEditPlan{
        std::move(candidate),
        lineStart + newCaret
    };
}

} // namespace nordwrite
