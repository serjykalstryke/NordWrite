#include "../manuscript_format.h"

#include <iostream>
#include <stdexcept>
#include <string>

using namespace nordwrite;

void check(bool value, const char* message)
{
    if (!value)
        throw std::runtime_error(message);
}

int main()
{
    const std::string text =
        "# Chapter One\n"
        "This is **bold**, *italic* and ***both***.\n"
        "- A list item\n"
        "> A quotation\n"
        "An unmatched * marker\n"
        "Unicode: **café**";

    const auto runs = parseManuscript(text);

    std::string visible;
    std::string restored;

    bool bold = false;
    bool italic = false;
    bool combined = false;
    bool heading = false;
    bool quotation = false;
    bool unicode = false;

    size_t position = 0;

    for (const auto& run : runs) {
        check(run.start == position,
              "Source ranges contain gaps or overlaps");

        check(run.end > run.start,
              "Empty formatting range");

        const auto part = text.substr(
            run.start, run.end - run.start);

        restored += part;
        position = run.end;

        if (run.marker)
            continue;

        visible += part;

        if (part == "bold")
            bold = run.bold && !run.italic;

        if (part == "italic")
            italic = run.italic && !run.bold;

        if (part == "both")
            combined = run.bold && run.italic;

        if (part == "Chapter One")
            heading =
                run.bold &&
                run.block == BlockKind::Heading;

        if (part == "A quotation")
            quotation =
                run.italic &&
                run.block == BlockKind::Quote;

        if (part == "café")
            unicode = run.bold;
    }

    check(restored == text,
          "Original source was not preserved");

    check(bold, "Bold formatting failed");
    check(italic, "Italic formatting failed");
    check(combined, "Combined formatting failed");
    check(heading, "Heading formatting failed");
    check(quotation, "Quotation formatting failed");
    check(unicode, "Unicode formatting failed");

    check(visible.find("***both***") ==
          std::string::npos,
          "Formatting delimiters were not identified");

    check(visible.find("unmatched * marker") !=
          std::string::npos,
          "Literal punctuation was lost");

    std::cout << "All manuscript formatting tests passed.\n";
}
