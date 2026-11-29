#pragma once

#include "manuscript_format.h"

#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace nordwrite {

// One byte of the visible document, with its
// corresponding source position and formatting.

struct VisualByte {
    char value;
    size_t source;
    BlockKind block;
    bool bold;
    bool italic;
    bool underline = false;
    bool strikethrough = false;
    int script = 0;
};

struct VisualEditPlan {
    std::string source;
    size_t cursor;
};

inline std::vector<VisualByte> projectVisualBytes(
    std::string_view source,
    std::vector<EmphasisPair>* pairs = nullptr)
{
    std::vector<VisualByte> result;

    for (const auto& run :
         parseManuscript(source, pairs)) {

        if (run.marker &&
            !(run.blockMarker &&
              isListBlock(run.block)))
            continue;

        for (size_t i = run.start; i < run.end; ++i) {
            result.push_back({
                source[i],
                i,
                run.block,
                run.bold,
                run.italic,
                run.underline,
                run.strikethrough,
                run.script
            });
        }
    }

    return result;
}

inline std::string visualText(std::string_view source)
{
    std::string result;

    for (const auto& byte : projectVisualBytes(source))
        result += byte.value;

    return result;
}

inline bool sameVisualByte(
    const VisualByte& a,
    const VisualByte& b)
{
    return a.value == b.value &&
           a.block == b.block &&
           a.bold == b.bold &&
           a.italic == b.italic &&
           a.underline == b.underline &&
           a.strikethrough == b.strikethrough &&
           a.script == b.script;
}

inline bool utf8Boundary(
    const std::vector<VisualByte>& text,
    size_t offset)
{
    return offset <= text.size() &&
           (offset == text.size() ||
            (static_cast<unsigned char>(
                text[offset].value) & 0xc0) != 0x80);
}

// Delete a visible range without directly deleting
// the hidden delimiters surrounding that range.

inline std::optional<VisualEditPlan> planVisualErase(
    std::string_view source,
    size_t begin,
    size_t end)
{
    std::vector<EmphasisPair> pairs;

    const auto visible =
        projectVisualBytes(source, &pairs);

    if (begin >= end ||
        !utf8Boundary(visible, begin) ||
        !utf8Boundary(visible, end))
        return {};

    std::vector<bool> removed(source.size(), false);
    std::vector<VisualByte> expected;

    // Count retained visible bytes by source offset.
    std::vector<size_t> retained(source.size() + 1, 0);

    for (size_t i = 0; i < visible.size(); ++i) {
        const auto& byte = visible[i];

        if (i >= begin && i < end) {
            removed[byte.source] = true;
        } else {
            expected.push_back(byte);
            retained[byte.source + 1] = 1;
        }
    }

    for (size_t i = 1; i < retained.size(); ++i)
        retained[i] += retained[i - 1];

    // Remove both delimiters when no visible
    // content remains inside their formatted range.

    for (const auto& pair : pairs) {
        const size_t first = pair.open + pair.width;

        if (retained[pair.close] == retained[first]) {
            for (size_t j = 0; j < pair.width; ++j) {
                removed[pair.open + j] = true;
                removed[pair.close + j] = true;
            }
        }
    }

    std::string candidate;
    candidate.reserve(source.size());

    for (size_t i = 0; i < source.size(); ++i) {
        if (!removed[i])
            candidate += source[i];
    }

    const auto projected =
        projectVisualBytes(candidate);

    // Check that the edit has not changed the meaning
    // or appearance of any remaining visible content.

    if (projected.size() != expected.size())
        return {};

    for (size_t i = 0; i < expected.size(); ++i) {
        if (!sameVisualByte(projected[i], expected[i]))
            return {};
    }

    size_t cursor = candidate.size();

    if (begin > 0 && begin <= projected.size()) {
        cursor = projected[begin - 1].source + 1;
    } else if (!projected.empty()) {
        cursor = projected.front().source;
    }

    return VisualEditPlan{
        std::move(candidate), cursor
    };
}

// Insert at a source caret position. Existing content
// must retain its visible text and formatting.


// Validate the visible result of a source transaction.

inline bool validateVisualReplacement(
    const std::vector<VisualByte>& before,
    const std::vector<VisualByte>& after,
    size_t begin,
    size_t end,
    std::string_view value)
{
    if (begin > end || end > before.size())
        return false;

    if (after.size() !=
        before.size() - (end - begin) + value.size())
        return false;

    for (size_t i = 0; i < begin; ++i) {
        if (!sameVisualByte(before[i], after[i]))
            return false;
    }

    for (size_t i = 0; i < value.size(); ++i) {
        if (after[begin + i].value != value[i])
            return false;
    }

    for (size_t i = end; i < before.size(); ++i) {
        const size_t target =
            begin + value.size() + i - end;

        if (!sameVisualByte(before[i], after[target]))
            return false;
    }

    return true;
}

inline std::optional<VisualEditPlan> planVisualInsert(
    std::string_view source,
    size_t cursor,
    std::string_view value)
{
    if (cursor > source.size() || value.empty())
        return {};

    if (cursor < source.size() &&
        (static_cast<unsigned char>(
            source[cursor]) & 0xc0) == 0x80)
        return {};

    std::vector<EmphasisPair> pairs;

    const auto before =
        projectVisualBytes(source, &pairs);

    for (const auto& run : parseManuscript(source)) {
        if (run.marker &&
            cursor > run.start &&
            cursor < run.end)
            return {};
    }

    size_t position = 0;

    while (position < before.size() &&
           before[position].source < cursor)
        ++position;

    const auto attempt =
        [&](size_t at, std::string_view insertion)
            -> std::optional<VisualEditPlan>
    {
        std::string candidate(source);

        candidate.insert(at, insertion);

        if (!validateVisualReplacement(
                before,
                projectVisualBytes(candidate),
                position,
                position,
                value))
            return {};

        return VisualEditPlan{
            std::move(candidate),
            at + insertion.size()
        };
    };

    // Ordinary insertion, including plain multiline text.

    if (auto result = attempt(cursor, value))
        return result;

    if (value.find('\n') == std::string_view::npos)
        return {};

    // Try equivalent visible caret positions at
    // formatting boundaries.

    const size_t left =
        position > 0
            ? before[position - 1].source + 1
            : 0;

    const size_t right =
        position < before.size()
            ? before[position].source
            : source.size();

    if (left != cursor) {
        if (auto result = attempt(left, value))
            return result;
    }

    if (right != cursor && right != left) {
        if (auto result = attempt(right, value))
            return result;
    }

    // Split existing emphasis across paragraphs.
    // Each paragraph receives balanced delimiters.

    size_t activeMarks = 0;

    for (const auto& pair : pairs) {
        if (pair.open + pair.width < cursor &&
            cursor < pair.close)
            activeMarks += pair.width;
    }

    if (!activeMarks || activeMarks > 3)
        return {};

    const std::string marks(activeMarks, '*');

    std::string insertion;
    size_t begin = 0;
    bool first = true;

    while (true) {
        const size_t newline =
            value.find('\n', begin);

        if (newline == std::string_view::npos) {
            insertion += marks;
            insertion += value.substr(begin);
            break;
        }

        const auto part =
            value.substr(begin, newline - begin);

        if (first) {
            insertion += part;
            insertion += marks;
        } else if (!part.empty()) {
            insertion += marks;
            insertion += part;
            insertion += marks;
        }

        insertion += '\n';

        begin = newline + 1;
        first = false;
    }

    return attempt(cursor, insertion);
}

// Replace visible selected text atomically.

inline std::optional<VisualEditPlan> planVisualReplace(
    std::string_view source,
    size_t begin,
    size_t end,
    std::string_view value)
{
    if (value.empty())
        return planVisualErase(source, begin, end);

    const auto before = projectVisualBytes(source);

    if (begin >= end ||
        !utf8Boundary(before, begin) ||
        !utf8Boundary(before, end))
        return {};

    const size_t first = before[begin].source;
    const size_t last = before[end - 1].source + 1;

    // Prefer editing inside an existing formatted run.
    // This preserves formatting even when every letter
    // of a bold or italic word is replaced.

    if (last - first == end - begin) {
        std::string candidate(source);

        candidate.replace(first, last - first, value);

        if (validateVisualReplacement(
                before,
                projectVisualBytes(candidate),
                begin,
                end,
                value)) {
            return VisualEditPlan{
                std::move(candidate),
                first + value.size()
            };
        }
    }

    // Otherwise compose deletion and insertion in memory.
    // The caller commits only the final transaction.

    const auto erased =
        planVisualErase(source, begin, end);

    if (!erased)
        return {};

    const auto inserted = planVisualInsert(
        erased->source,
        erased->cursor,
        value);

    if (!inserted)
        return {};

    if (!validateVisualReplacement(
            before,
            projectVisualBytes(inserted->source),
            begin,
            end,
            value))
        return {};

    return inserted;
}


// Translate native source coordinates into
// visible document coordinates.

inline size_t visualOffset(
    const std::vector<VisualByte>& visible,
    size_t sourceOffset)
{
    return size_t(std::lower_bound(
        visible.begin(), visible.end(),
        sourceOffset,
        [](const VisualByte& byte, size_t offset) {
            return byte.source < offset;
        }) - visible.begin());
}

inline std::optional<VisualEditPlan>
planVisualSourceEdit(
    std::string_view source,
    size_t start,
    size_t end,
    std::string_view value)
{
    if (start > end || end > source.size())
        return {};

    const auto visible =
        projectVisualBytes(source);

    const size_t begin =
        visualOffset(visible, start);

    const size_t finish =
        visualOffset(visible, end);

    if (begin != finish) {
        return planVisualReplace(
            source, begin, finish, value);
    }

    if (value.empty()) {
        return VisualEditPlan{
            std::string(source), start
        };
    }

    if (auto result =
            planVisualInsert(source, start, value))
        return result;

    // Equivalent visible caret positions on either
    // side of concealed formatting delimiters.

    const size_t left =
        begin > 0
            ? visible[begin - 1].source + 1
            : 0;

    const size_t right =
        begin < visible.size()
            ? visible[begin].source
            : source.size();

    if (left != start) {
        if (auto result =
                planVisualInsert(source, left, value))
            return result;
    }

    if (right != start && right != left)
        return planVisualInsert(source, right, value);

    return {};
}

struct VisualFormatPlan {
    std::string source;
    size_t start;
    size_t end;
};

// Toggle emphasis without changing visible text
// or the formatting of unselected characters.

inline std::optional<VisualFormatPlan>
planVisualEmphasis(
    std::string_view source,
    size_t start,
    size_t end,
    size_t width)
{
    if ((width != 1 && width != 2) ||
        start >= end || end > source.size())
        return {};

    std::vector<EmphasisPair> pairs;

    const auto before =
        projectVisualBytes(source, &pairs);

    const size_t begin =
        visualOffset(before, start);

    const size_t finish =
        visualOffset(before, end);

    if (begin >= finish ||
        !utf8Boundary(before, begin) ||
        !utf8Boundary(before, finish))
        return {};

    const auto active = [width](const VisualByte& b) {
        return width == 2 ? b.bold : b.italic;
    };

    bool remove = true;

    for (size_t i = begin; i < finish; ++i) {
        if (before[i].value == '\n')
            return {};

        remove = remove && active(before[i]);
    }

    const auto validate =
        [&](std::string candidate)
            -> std::optional<VisualFormatPlan>
    {
        const auto after =
            projectVisualBytes(candidate);

        if (before.size() != after.size())
            return {};

        for (size_t i = 0; i < before.size(); ++i) {
            auto expected = before[i];

            if (i >= begin && i < finish) {
                if (width == 2)
                    expected.bold = !remove;
                else
                    expected.italic = !remove;
            }

            if (!sameVisualByte(expected, after[i]))
                return {};
        }

        return VisualFormatPlan{
            std::move(candidate),
            after[begin].source,
            after[finish - 1].source + 1
        };
    };

    if (remove) {
        for (const auto& pair : pairs) {
            if (pair.width != width)
                continue;

            if (visualOffset(
                    before, pair.open + width) != begin ||
                visualOffset(
                    before, pair.close) != finish)
                continue;

            std::string candidate(source);

            candidate.erase(pair.close, width);
            candidate.erase(pair.open, width);

            if (auto result =
                    validate(std::move(candidate)))
                return result;
        }

        return {};
    }

    const std::string mark(width, '*');

    std::string candidate(source);

    candidate.insert(
        before[finish - 1].source + 1, mark);

    candidate.insert(
        before[begin].source, mark);

    return validate(std::move(candidate));
}

} // namespace nordwrite
