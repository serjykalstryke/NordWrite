#pragma once

#include <algorithm>
#include <cctype>
#include <cstddef>
#include <optional>
#include <string_view>
#include <vector>

namespace nordwrite {

enum class BlockKind {
    Paragraph,
    Heading,
    Subheading,
    Quote,
    ListItem,
    OrderedListItem
};

inline bool isListBlock(BlockKind block)
{
    return block == BlockKind::ListItem ||
           block == BlockKind::OrderedListItem;
}

struct ListPrefix {
    BlockKind block;
    size_t length;
    unsigned number = 0;
};

inline std::optional<ListPrefix>
listPrefix(std::string_view line)
{
    if (line.starts_with("- "))
        return ListPrefix{
            BlockKind::ListItem, 2, 0
        };

    size_t i = 0;
    unsigned number = 0;

    while (i < line.size() &&
           i < 9 &&
           line[i] >= '0' &&
           line[i] <= '9') {

        number = number * 10 +
            unsigned(line[i] - '0');

        ++i;
    }

    if (i > 0 &&
        line.substr(i).starts_with(". ")) {

        return ListPrefix{
            BlockKind::OrderedListItem,
            i + 2,
            number
        };
    }

    return {};
}

// Shared document typography hierarchy.
inline double blockFontScale(BlockKind block)
{
    switch (block) {
    case BlockKind::Heading:
        return 1.45;
    case BlockKind::Subheading:
        return 1.20;
    default:
        return 1.;
    }
}

inline int blockFontWeight(BlockKind block, bool bold)
{
    if (block == BlockKind::Heading)
        return 700;

    if (block == BlockKind::Subheading)
        return 600;

    return bold ? 700 : 400;
}

struct EmphasisPair {
    size_t open;
    size_t close;
    size_t width;
};

struct ManuscriptRun {
    size_t start = 0;
    size_t end = 0;

    BlockKind block = BlockKind::Paragraph;

    bool bold = false;
    bool italic = false;
    bool marker = false;
    bool blockMarker = false;
    bool underline = false;
    bool strikethrough = false;
    int script = 0;
};

// Source positions are UTF-8 byte offsets.
// The parser never modifies the underlying document.

inline std::vector<ManuscriptRun>
parseLegacyManuscript(
    std::string_view text,
    std::vector<EmphasisPair>* pairs = nullptr)
{
    std::vector<ManuscriptRun> result;

    if (pairs)
        pairs->clear();

    struct Delimiter {
        size_t start;
        size_t width;
    };

    struct Event {
        size_t position;
        int bold = 0;
        int italic = 0;
        int marker = 0;
    };

    const auto whitespace = [](char c) {
        return std::isspace(
            static_cast<unsigned char>(c)) != 0;
    };

    size_t begin = 0;

    while (begin < text.size()) {
        const size_t end = std::min(
            text.find('\n', begin), text.size());

        auto block = BlockKind::Paragraph;
        size_t prefix = 0;

        const auto line =
            text.substr(begin, end - begin);

        if (line.starts_with("## ")) {
            block = BlockKind::Subheading;
            prefix = 3;
        } else if (line.starts_with("# ")) {
            block = BlockKind::Heading;
            prefix = 2;
        } else if (line.starts_with("> ")) {
            block = BlockKind::Quote;
            prefix = 2;
        } else if (auto list = listPrefix(line)) {
            block = list->block;
            prefix = list->length;
        }

        const size_t content = begin + prefix;

        if (prefix) {
            result.push_back({
                begin, content, block,
                false, false, true, true
            });
        }

        std::vector<Delimiter> stack;
        std::vector<Event> events;

        auto mark = [&](size_t start, size_t stop) {
            events.push_back({start, 0, 0, 1});
            events.push_back({stop, 0, 0, -1});
        };

        for (size_t i = content; i < end;) {
            // Escaped punctuation remains literal.
            if (text[i] == '\\' && i + 1 < end) {
                i += 2;
                continue;
            }

            if (text[i] != '*') {
                ++i;
                continue;
            }

            size_t stop = i;

            while (stop < end && text[stop] == '*')
                ++stop;

            size_t remaining = stop - i;

            if (remaining > 3) {
                i = stop;
                continue;
            }

            const bool canClose =
                i > content &&
                !whitespace(text[i - 1]);

            const bool canOpen =
                stop < end &&
                !whitespace(text[stop]);

            size_t position = i;

            if (canClose) {
                while (!stack.empty() &&
                       remaining >= stack.back().width) {

                    const auto open = stack.back();
                    stack.pop_back();

                    const size_t width = open.width;

                    if (open.start + width < position) {
                        if (pairs)
                            pairs->push_back({
                                open.start,
                                position,
                                width
                            });

                        mark(open.start,
                             open.start + width);

                        mark(position,
                             position + width);

                        events.push_back({
                            open.start + width,
                            width == 2 ? 1 : 0,
                            width == 1 ? 1 : 0,
                            0
                        });

                        events.push_back({
                            position,
                            width == 2 ? -1 : 0,
                            width == 1 ? -1 : 0,
                            0
                        });
                    }

                    position += width;
                    remaining -= width;
                }
            }

            if (canOpen) {
                while (remaining) {
                    const size_t width =
                        remaining >= 2 ? 2 : 1;

                    stack.push_back({position, width});

                    position += width;
                    remaining -= width;
                }
            }

            i = stop;
        }

        std::sort(
            events.begin(), events.end(),
            [](const Event& a, const Event& b) {
                return a.position < b.position;
            });

        const bool heading =
            block == BlockKind::Heading ||
            block == BlockKind::Subheading;

        const bool quote =
            block == BlockKind::Quote;

        int bold = 0;
        int italic = 0;
        int marker = 0;

        size_t position = content;
        size_t index = 0;

        while (position < end) {
            while (index < events.size() &&
                   events[index].position == position) {

                bold += events[index].bold;
                italic += events[index].italic;
                marker += events[index].marker;

                ++index;
            }

            const size_t next =
                index < events.size()
                    ? events[index].position : end;

            if (next > position) {
                result.push_back({
                    position,
                    next,
                    block,
                    heading || bold > 0,
                    quote || italic > 0,
                    marker > 0,
                    false
                });
            }

            position = next;
        }

        if (end < text.size()) {
            result.push_back({
                end, end + 1,
                BlockKind::Paragraph
            });

            begin = end + 1;
        } else {
            break;
        }
    }

    return result;
}


// Recognize balanced inline HTML emphasis alongside
// conventional Markdown emphasis.


inline std::vector<ManuscriptRun> parseManuscript(
    std::string_view text,
    std::vector<EmphasisPair>* pairs = nullptr)
{
    auto legacy = parseLegacyManuscript(text, pairs);

    if (text.find('<') == std::string_view::npos)
        return legacy;

    struct Tag {
        size_t start, end;
        size_t style;
        bool opening;
    };

    const std::string_view opening[] = {
        "<strong>", "<em>", "<u>", "<s>", "<sup>", "<sub>"
    };

    const std::string_view closing[] = {
        "</strong>", "</em>", "</u>", "</s>", "</sup>", "</sub>"
    };

    std::vector<Tag> stack;
    std::vector<int> delta[6];

    for (auto& values : delta)
        values.resize(text.size() + 1, 0);

    std::vector<bool> hidden(text.size(), false);

    bool found = false;

    for (size_t i = 0; i < text.size();) {
        if (text[i] == '\n') {
            stack.clear();
            ++i;
            continue;
        }

        const auto rest = text.substr(i);

        size_t length = 0;
        size_t style = 0;
        bool opens = false;

        for (size_t k = 0; k < 6; ++k) {
            if (rest.starts_with(opening[k])) {
                length = opening[k].size();
                style = k;
                opens = true;
                break;
            }

            if (rest.starts_with(closing[k])) {
                length = closing[k].size();
                style = k;
                break;
            }
        }

        if (!length) {
            ++i;
            continue;
        }

        Tag tag{i, i + length, style, opens};

        if (opens) {
            stack.push_back(tag);
        } else if (!stack.empty() &&
                   stack.back().style == style) {

            const auto open = stack.back();
            stack.pop_back();

            if (open.end < tag.start) {
                ++delta[style][open.end];
                --delta[style][tag.start];

                for (size_t j = open.start;
                     j < open.end; ++j)
                    hidden[j] = true;

                for (size_t j = tag.start;
                     j < tag.end; ++j)
                    hidden[j] = true;

                found = true;
            }
        } else {
            stack.clear();
        }

        i += length;
    }

    if (!found)
        return legacy;

    std::vector<ManuscriptRun> result;

    int active[6] = {};

    for (const auto& original : legacy) {
        for (size_t i = original.start;
             i < original.end; ++i) {

            for (size_t k = 0; k < 6; ++k)
                active[k] += delta[k][i];

            auto run = original;

            run.start = i;
            run.end = i + 1;

            run.bold |= active[0] > 0;
            run.italic |= active[1] > 0;
            run.underline |= active[2] > 0;
            run.strikethrough |= active[3] > 0;

            run.script =
                active[4] > 0 ? 1 :
                active[5] > 0 ? -1 : 0;
            run.marker |= hidden[i];

            if (!result.empty()) {
                auto& last = result.back();

                if (last.end == run.start &&
                    last.block == run.block &&
                    last.bold == run.bold &&
                    last.italic == run.italic &&
                    last.underline == run.underline &&
                    last.strikethrough ==
                        run.strikethrough &&
                    last.script == run.script &&
                    last.marker == run.marker &&
                    last.blockMarker == run.blockMarker) {

                    last.end = run.end;
                    continue;
                }
            }

            result.push_back(run);
        }
    }

    return result;
}


inline double scriptSizeMultiplier(int script)
{
    return script == 0 ? 1. : .70;
}

inline double scriptBaselineShift(int script)
{
    if (script == 1)
        return -.45;

    if (script == -1)
        return .30;

    return 0.;
}

} // namespace nordwrite
