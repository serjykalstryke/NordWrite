#pragma once

#include "visual_style.h"
#include "paragraph_format.h"

namespace nordwrite {

// Normalize the contiguous numbered list containing
// the given caret, preserving its starting number.

inline std::optional<VisualEditPlan>
normalizeOrderedListAt(
    std::string_view source,
    size_t position,
    std::optional<size_t> listPosition = {})
{
    if (position > source.size() ||
        listPosition.value_or(position) > source.size())
        return {};

    const auto lineStart = [&](size_t offset) {
        if (!offset)
            return size_t(0);

        const auto previous =
            source.rfind('\n', offset - 1);

        return previous == std::string_view::npos
            ? size_t(0) : previous + 1;
    };

    const auto markerAt = [&](size_t offset) {
        const auto end = std::min(
            source.find('\n', offset),
            source.size());

        return listPrefix(source.substr(
            offset, end - offset));
    };

    size_t first =
        lineStart(listPosition.value_or(position));

    auto marker = markerAt(first);

    if (!marker ||
        marker->block != BlockKind::OrderedListItem)
        return VisualEditPlan{
            std::string(source), position
        };

    // Locate the beginning of this list.

    while (first > 0) {
        const size_t previous =
            lineStart(first - 1);

        auto preceding = markerAt(previous);

        if (!preceding ||
            preceding->block !=
                BlockKind::OrderedListItem)
            break;

        first = previous;
        marker = preceding;
    }

    unsigned number = marker->number;

    VisualEditPlan result{
        std::string(source.substr(0, first)),
        position
    };

    size_t current = first;

    while (current < source.size()) {
        auto item = markerAt(current);

        if (!item ||
            item->block != BlockKind::OrderedListItem)
            break;

        if (number > 999999999)
            return {};

        const size_t end = std::min(
            source.find('\n', current),
            source.size());

        const std::string prefix =
            std::to_string(number++) + ". ";

        if (position >= current &&
            position <= end) {

            const size_t local =
                position - current;

            result.cursor = result.source.size() +
                (local < item->length
                    ? std::min(local, prefix.size())
                    : prefix.size() +
                        local - item->length);
        }

        result.source += prefix;

        result.source += source.substr(
            current + item->length,
            end - current - item->length);

        if (end == source.size()) {
            current = end;
            break;
        }

        result.source += '\n';
        current = end + 1;
    }

    if (position >= current)
        result.cursor =
            result.source.size() + position - current;

    result.source += source.substr(current);

    return result;
}

// Handle Enter inside a list item using visible
// character ranges, not hidden formatting syntax.

inline std::optional<VisualEditPlan>
planListReturn(
    std::string_view source,
    size_t caret)
{
    if (caret > source.size())
        return {};

    const size_t previous = caret
        ? source.rfind('\n', caret - 1)
        : std::string_view::npos;

    const size_t first =
        previous == std::string_view::npos
            ? 0 : previous + 1;

    const size_t last = std::min(
        source.find('\n', caret),
        source.size());

    const auto line = source.substr(
        first, last - first);

    const auto marker = listPrefix(line);

    if (!marker)
        return {};

    const auto visible = projectVisualBytes(line);

    const size_t at =
        visualOffset(visible, caret - first);

    if (visible.size() < marker->length ||
        at < marker->length ||
        !utf8Boundary(visible, at))
        return {};

    const bool empty = std::all_of(
        visible.begin() + marker->length,
        visible.end(),
        [](const VisualByte& byte) {
            return std::isspace(
                static_cast<unsigned char>(
                    byte.value)) != 0;
        });

    // Enter on an empty list item exits the list.

    if (empty) {
        std::string candidate(source);

        candidate.erase(first, last - first);

        return VisualEditPlan{
            std::move(candidate), first
        };
    }

    // Split the styled content into two items.
    // Both retain their original character styles.

    std::vector<VisualByte> left(
        visible.begin(),
        visible.begin() + at);

    std::vector<VisualByte> right(
        visible.begin(),
        visible.begin() + marker->length);

    right.insert(
        right.end(),
        visible.begin() + at,
        visible.end());

    const auto firstItem =
        serializeStyledLine(line, left);

    const auto secondItem =
        serializeStyledLine(line, right);

    if (!firstItem || !secondItem)
        return {};

    const auto projected =
        projectVisualBytes(*secondItem);

    const size_t nextCaret =
        projected.size() > marker->length
            ? projected[marker->length].source
            : secondItem->size();

    std::string candidate(source);

    candidate.replace(
        first,
        last - first,
        *firstItem + "\n" + *secondItem);

    const size_t destination =
        first + firstItem->size() +
        1 + nextCaret;

    if (marker->block ==
        BlockKind::OrderedListItem) {

        return normalizeOrderedListAt(
            candidate, destination);
    }

    return VisualEditPlan{
        std::move(candidate), destination
    };
}


inline std::optional<ParagraphFormatPlan>
planListParagraphStyle(
    std::string_view source,
    size_t start,
    size_t end,
    BlockKind kind)
{
    auto plan = planParagraphStyle(
        source, start, end, kind);

    if (!plan || kind != BlockKind::OrderedListItem)
        return plan;

    auto first = normalizeOrderedListAt(
        plan->source, plan->start, plan->start);

    auto last = normalizeOrderedListAt(
        plan->source, plan->end, plan->start);

    if (!first || !last ||
        first->source != last->source)
        return {};

    return ParagraphFormatPlan{
        std::move(first->source),
        first->cursor,
        last->cursor
    };
}

inline bool caretInsideList(
    std::string_view source,
    size_t caret)
{
    if (caret > source.size())
        return false;

    const auto previous = caret
        ? source.rfind('\n', caret - 1)
        : std::string_view::npos;

    const size_t first =
        previous == std::string_view::npos
            ? 0 : previous + 1;

    return listPrefix(
        source.substr(first)).has_value();
}

} // namespace nordwrite
