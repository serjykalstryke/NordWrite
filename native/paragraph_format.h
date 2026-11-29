#pragma once

#include "manuscript_format.h"

#include <algorithm>
#include <optional>
#include <string>
#include <string_view>

namespace nordwrite {

struct ParagraphFormatPlan {
    std::string source;
    size_t start;
    size_t end;
};

inline std::string_view blockPrefix(BlockKind block)
{
    switch (block) {
    case BlockKind::Heading: return "# ";
    case BlockKind::Subheading: return "## ";
    case BlockKind::Quote: return "> ";
    case BlockKind::ListItem: return "- ";
    case BlockKind::OrderedListItem: return "1. ";
    default: return "";
    }
}

inline BlockKind paragraphKind(std::string_view line)
{
    if (auto marker = listPrefix(line))
        return marker->block;

    for (auto kind : {
        BlockKind::Subheading,
        BlockKind::Heading,
        BlockKind::Quote,
        BlockKind::ListItem
    }) {
        if (line.starts_with(blockPrefix(kind)))
            return kind;
    }

    return BlockKind::Paragraph;
}

inline std::optional<BlockKind>
selectedParagraphKind(
    std::string_view source,
    size_t start,
    size_t end)
{
    if (start > end || end > source.size())
        return {};

    std::optional<BlockKind> result;

    for (size_t first = 0;
         first <= source.size();) {

        const size_t last = std::min(
            source.find('\n', first),
            source.size());

        const bool affected = start == end
            ? first <= start && start <= last
            : start <= last && end > first;

        if (affected) {
            const auto kind = paragraphKind(
                source.substr(first, last - first));

            if (result && *result != kind)
                return {};

            result = kind;
        }

        if (last == source.size())
            break;

        first = last + 1;
    }

    return result;
}

inline std::optional<ParagraphFormatPlan>
planParagraphStyle(
    std::string_view source,
    size_t start,
    size_t end,
    BlockKind target)
{
    if (start > end || end > source.size())
        return {};

    const auto boundary = [&](size_t offset) {
        return offset == source.size() ||
            (static_cast<unsigned char>(
                source[offset]) & 0xc0) != 0x80;
    };

    if (!boundary(start) || !boundary(end))
        return {};

    ParagraphFormatPlan result{};

    const auto prefix = blockPrefix(target);

    for (size_t first = 0;
         first <= source.size();) {

        const size_t last = std::min(
            source.find('\n', first),
            source.size());

        const auto line = source.substr(
            first, last - first);

        const bool affected = start == end
            ? first <= start && start <= last
            : start <= last && end > first;

        const auto originalKind =
            paragraphKind(line);

        const auto list = listPrefix(line);

        const auto originalPrefix = list
            ? line.substr(0, list->length)
            : blockPrefix(originalKind);

        const auto replacementPrefix =
            affected && target != originalKind
                ? prefix : originalPrefix;

        const size_t destination =
            result.source.size();

        // Preserve caret and selection positions
        // relative to the paragraph's content.

        const auto remap = [&](size_t position) {
            const size_t local = position - first;

            if (!affected ||
                replacementPrefix == originalPrefix)
                return destination + local;

            const size_t contentOffset =
                local > originalPrefix.size()
                    ? local - originalPrefix.size()
                    : 0;

            return destination +
                replacementPrefix.size() +
                contentOffset;
        };

        if (first <= start && start <= last)
            result.start = remap(start);

        if (first <= end && end <= last)
            result.end = remap(end);

        // Replace only the paragraph marker.
        // Inline formatting remains untouched.

        result.source += replacementPrefix;
        result.source += line.substr(
            originalPrefix.size());

        if (last == source.size())
            break;

        result.source += '\n';
        first = last + 1;
    }

    return result;
}

} // namespace nordwrite
