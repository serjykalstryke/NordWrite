#include "../visual_style.h"
#include "../paragraph_format.h"
#include "../list_edit.h"

#include <iostream>
#include <stdexcept>

using namespace nordwrite;

static void check(bool value, const char* message)
{
    if (!value)
        throw std::runtime_error(message);
}

static void erase(
    std::string_view source,
    size_t begin,
    size_t end,
    std::string_view expected)
{
    const auto result =
        planVisualErase(source, begin, end);

    check(result.has_value(),
          "Valid deletion was rejected");

    check(result->source == expected,
          "Unexpected deletion result");
}

static void insert(
    std::string_view source,
    size_t cursor,
    std::string_view value,
    std::string_view expected)
{
    const auto result =
        planVisualInsert(source, cursor, value);

    check(result.has_value(),
          "Valid insertion was rejected");

    check(result->source == expected,
          "Unexpected insertion result");
}

int main()
{
    // Deleting within formatted text.

    erase("**quiet**", 4, 5, "**quie**");
    erase("*quiet*", 0, 1, "*uiet*");
    erase("***abc***", 1, 2, "***ac***");

    // Deleting the entire formatted range.

    erase("**quiet**", 0, 5, "");
    erase("***abc***", 0, 3, "");
    erase("x **abc** y", 2, 5, "x  y");

    // Preserve unrelated formatting.

    erase("**abc** and *def*", 1, 2,
          "**ac** and *def*");

    // Insertion inside existing formatting.

    insert("**abc**", 3, "X", "**aXbc**");
    insert("*abc*", 2, "X", "*aXbc*");
    insert("***abc***", 4, "X", "***aXbc***");

    // Insertion outside a formatted range.

    insert("**abc**", 7, " next",
           "**abc** next");

    // UTF-8 character boundaries.

    erase("**café**", 3, 5, "**caf**");

    check(!planVisualErase("**café**", 4, 5),
          "Deletion split a UTF-8 character");

    // Reject operations that would alter
    // unrelated formatting or reveal syntax.

    check(!planVisualErase("**a** **b**", 1, 2),
          "Adjacent formatting collision accepted");

    check(!planVisualInsert("**abc**", 1, "X"),
          "Insertion inside a delimiter accepted");


    // Join ordinary paragraphs.

    erase("abc\ndef", 2, 5, "abef");
    erase("abc\ndef", 3, 4, "abcdef");

    // Preserve emphasis when joining paragraphs.

    erase("**abc**\ndef", 3, 4,
          "**abc**def");

    // Ordinary paragraph insertion.

    insert("abcdef", 3, "\n", "abc\ndef");

    insert("abc", 3, "\ndef\nghi",
           "abc\ndef\nghi");

    // Split formatted paragraphs.

    insert("**abc**", 3, "\n",
           "**a**\n**bc**");

    insert("*abc*", 2, "\n",
           "*a*\n*bc*");

    insert("***abc***", 4, "\n",
           "***a***\n***bc***");

    // Preserve an empty paragraph within a split.

    insert("**abc**", 3, "\n\n",
           "**a**\n\n**bc**");

    // Enter at the end of bold text.

    insert("**abc**", 5, "\n",
           "**abc**\n");

    // Replace an entire formatted word.

    {
        const auto result = planVisualReplace(
            "A **quiet** morning",
            2, 7, "peaceful");

        check(result.has_value(),
              "Formatted replacement rejected");

        check(result->source ==
              "A **peaceful** morning",
              "Replacement lost bold formatting");
    }

    // Replace selected multiline text.

    {
        const auto result = planVisualReplace(
            "abc\ndef", 2, 5, "XYZ");

        check(result.has_value(),
              "Multiline replacement rejected");

        check(result->source == "abXYZef",
              "Unexpected multiline replacement");
    }

    // Do not silently convert paragraph text
    // into a heading during a paragraph join.

    check(!planVisualErase(
        "# Heading\nParagraph", 7, 8),
        "Paragraph join changed block semantics");


    // Native Backspace across hidden closing markers.

    {
        const auto result =
            planVisualSourceEdit(
                "**abc**", 4, 7, "");

        check(result.has_value(),
              "Visual Backspace rejected");

        check(result->source == "**ab**",
              "Visual Backspace damaged formatting");
    }

    // Replace a selection spanning hidden delimiters.

    {
        const auto result =
            planVisualSourceEdit(
                "**abc**", 0, 7, "xyz");

        check(result.has_value(),
              "Visual replacement rejected");

        check(result->source == "**xyz**",
              "Visual replacement lost formatting");
    }

    // Apply bold to a visual selection.

    {
        const auto result =
            planVisualEmphasis("abc", 0, 3, 2);

        check(result.has_value(),
              "Bold command rejected");

        check(result->source == "**abc**",
              "Bold command failed");

        check(result->start == 2 &&
              result->end == 5,
              "Formatted selection misplaced");
    }

    // Remove emphasis without exposing its syntax.

    {
        const auto result =
            planVisualEmphasis("**abc**", 0, 7, 2);

        check(result.has_value(),
              "Remove bold rejected");

        check(result->source == "abc",
              "Remove bold failed");
    }

    // Apply italic to already bold text.

    {
        const auto result =
            planVisualEmphasis("**abc**", 2, 5, 1);

        check(result.has_value(),
              "Combined emphasis rejected");

        check(result->source == "***abc***",
              "Combined emphasis failed");
    }


    // Enable bold before entering text.
    {
        auto plan = planStyledInput(
            "", 0, 0, "Hello",
            InlineStyle{true, false});

        check(plan.has_value(),
              "Bold typing rejected");

        check(plan->source == "**Hello**",
              "New text was not bold");

        // Keep typing with bold enabled.
        auto next = planStyledInput(
            plan->source,
            plan->cursor, plan->cursor,
            " world",
            InlineStyle{true, false});

        check(next.has_value(),
              "Continued bold typing rejected");

        check(next->source == "**Hello world**",
              "Bold typing lost its style");

        // Turn bold off and continue typing.
        auto regular = planStyledInput(
            next->source,
            next->cursor, next->cursor,
            " again",
            InlineStyle{false, false});

        check(regular.has_value(),
              "Returning to regular typing failed");

        check(regular->source ==
              "**Hello world** again",
              "Regular text inherited bold");
    }

    // Apply bold to selected existing text.
    {
        auto plan = planStyledSelection(
            "Hello world", 6, 11, 2);

        check(plan.has_value(),
              "Selection formatting rejected");

        check(plan->source == "Hello **world**",
              "Selected text did not become bold");
    }

    // Remove bold from only part of a bold word.
    {
        auto plan = planStyledSelection(
            "**abc**", 3, 4, 2);

        check(plan.has_value(),
              "Partial style removal rejected");

        auto bytes = projectVisualBytes(plan->source);

        check(bytes.size() == 3 &&
              bytes[0].bold &&
              !bytes[1].bold &&
              bytes[2].bold,
              "Partial style removal affected other text");
    }

    // Switch from bold to bold-italic while typing.
    {
        auto plan = planStyledInput(
            "**abc**", 5, 5, "def",
            InlineStyle{true, true});

        check(plan.has_value(),
              "Combined typing style rejected");

        auto bytes = projectVisualBytes(plan->source);

        check(bytes.size() == 6,
              "Formatting syntax leaked into visible text");

        check(bytes[0].bold && !bytes[0].italic &&
              bytes[5].bold && bytes[5].italic,
              "Combined typing style was not preserved");
    }

    // Apply a style across paragraphs.
    {
        auto plan = planStyledSelection(
            "First\nSecond", 0, 12, 2);

        check(plan.has_value(),
              "Multiline formatting rejected");

        check(plan->source ==
              "**First**\n**Second**",
              "Multiline formatting failed");
    }

    // Explicit inline markup must remain invisible.
    check(
        visualText(
            "<strong>Bold</strong><em>Italic</em>")
            == "BoldItalic",
        "Inline markup became visible");


    // Enable underline before typing.
    {
        InlineStyle style{};
        style.underline = true;

        auto plan = planStyledInput(
            "", 0, 0, "Hello", style);

        check(plan.has_value(),
              "Underlined typing rejected");

        check(plan->source == "<u>Hello</u>",
              "Underline was not stored");

        auto bytes = projectVisualBytes(plan->source);

        for (const auto& byte : bytes)
            check(byte.underline,
                  "Underline missing from projection");
    }

    // Enable strikethrough before typing.
    {
        InlineStyle style{};
        style.strikethrough = true;

        auto plan = planStyledInput(
            "", 0, 0, "Hello", style);

        check(plan.has_value(),
              "Strikethrough typing rejected");

        check(plan->source == "<s>Hello</s>",
              "Strikethrough was not stored");
    }

    // Apply underline to an existing selection.
    {
        auto plan = planStyledSelection(
            "Hello world", 6, 11, UnderlineStyle);

        check(plan.has_value(),
              "Underline selection rejected");

        check(plan->source ==
              "Hello <u>world</u>",
              "Selection underline failed");
    }

    // Remove only the middle portion of underline.
    {
        auto plan = planStyledSelection(
            "<u>abc</u>", 4, 5, UnderlineStyle);

        check(plan.has_value(),
              "Partial underline removal rejected");

        auto bytes = projectVisualBytes(plan->source);

        check(bytes.size() == 3 &&
              bytes[0].underline &&
              !bytes[1].underline &&
              bytes[2].underline,
              "Unselected underline was lost");
    }

    // Combine all four character styles.
    {
        InlineStyle style{true, true, true, true};

        auto plan = planStyledInput(
            "", 0, 0, "Nord", style);

        check(plan.has_value(),
              "Combined formatting rejected");

        auto bytes = projectVisualBytes(plan->source);

        check(bytes.size() == 4,
              "Formatting markers became visible");

        for (const auto& byte : bytes) {
            check(byte.bold &&
                  byte.italic &&
                  byte.underline &&
                  byte.strikethrough,
                  "Combined formatting was lost");
        }
    }

    // Delete the contents of an underlined run.
    {
        auto plan = planStyledInput(
            "<u>abc</u>", 0, 10, "");

        check(plan.has_value(),
              "Decorated deletion rejected");

        check(plan->source.empty(),
              "Empty formatting markers remained");
    }


    // Superscript typing.
    {
        InlineStyle style{};

        setInlineStyle(
            style, SuperscriptStyle, true);

        auto plan = planStyledInput(
            "E = mc", 6, 6, "2", style);

        check(plan.has_value(),
              "Superscript typing rejected");

        check(plan->source ==
              "E = mc<sup>2</sup>",
              "Superscript was not stored");

        check(visualText(plan->source) ==
              "E = mc2",
              "Superscript markup became visible");

        auto bytes =
            projectVisualBytes(plan->source);

        check(bytes.back().script == 1,
              "Superscript position missing");
    }

    // Apply subscript to existing text.
    {
        auto plan = planStyledSelection(
            "H2O", 1, 2, SubscriptStyle);

        check(plan.has_value(),
              "Subscript selection rejected");

        check(plan->source ==
              "H<sub>2</sub>O",
              "Subscript selection failed");

        auto bytes =
            projectVisualBytes(plan->source);

        check(bytes.size() == 3 &&
              bytes[0].script == 0 &&
              bytes[1].script == -1 &&
              bytes[2].script == 0,
              "Subscript affected unselected text");

        // Switch the selected digit to superscript.

        auto raised = planStyledSelection(
            plan->source,
            plan->start,
            plan->end,
            SuperscriptStyle);

        check(raised.has_value(),
              "Changing script position failed");

        check(raised->source ==
              "H<sup>2</sup>O",
              "Superscript did not replace subscript");

        // Toggle superscript off.

        auto regular = planStyledSelection(
            raised->source,
            raised->start,
            raised->end,
            SuperscriptStyle);

        check(regular.has_value(),
              "Removing superscript failed");

        check(regular->source == "H2O",
              "Normal baseline was not restored");
    }

    // Script position and other character styles
    // remain independent.

    {
        InlineStyle style{
            true, true, true, true
        };

        setInlineStyle(
            style, SuperscriptStyle, true);

        auto plan = planStyledInput(
            "", 0, 0, "42", style);

        check(plan.has_value(),
              "Combined superscript rejected");

        const auto bytes =
            projectVisualBytes(plan->source);

        check(bytes.size() == 2,
              "Formatting markup leaked");

        for (const auto& byte : bytes) {
            check(byte.bold &&
                  byte.italic &&
                  byte.underline &&
                  byte.strikethrough &&
                  byte.script == 1,
                  "Combined formatting was lost");
        }

        setInlineStyle(
            style, SubscriptStyle, true);

        check(
            inlineStyleEnabled(
                style, SubscriptStyle) &&
            !inlineStyleEnabled(
                style, SuperscriptStyle),
            "Conflicting script positions enabled");

        check(style.bold &&
              style.italic &&
              style.underline &&
              style.strikethrough,
              "Changing script position lost styles");
    }

    // Partial removal of script formatting.
    {
        auto plan = planStyledSelection(
            "<sup>abc</sup>",
            6, 7, SuperscriptStyle);

        check(plan.has_value(),
              "Partial superscript removal rejected");

        const auto bytes =
            projectVisualBytes(plan->source);

        check(bytes.size() == 3 &&
              bytes[0].script == 1 &&
              bytes[1].script == 0 &&
              bytes[2].script == 1,
              "Unselected script formatting changed");
    }


    // Format the paragraph containing the caret.
    {
        auto plan = planParagraphStyle(
            "Chapter One", 5, 5,
            BlockKind::Heading);

        check(plan.has_value(),
              "Heading transaction rejected");

        check(plan->source == "# Chapter One",
              "Heading formatting failed");

        check(plan->start == 7 &&
              plan->end == 7,
              "Heading caret misplaced");
    }

    // Preserve existing character styles.
    {
        auto plan = planParagraphStyle(
            "**Chapter**", 2, 9,
            BlockKind::Heading);

        check(plan.has_value(),
              "Formatted heading rejected");

        check(plan->source == "# **Chapter**",
              "Inline formatting was lost");

        check(plan->start == 4 &&
              plan->end == 11,
              "Formatted selection misplaced");
    }

    // Replace existing paragraph formatting.
    {
        auto plan = planParagraphStyle(
            "## <u>Chapter</u>", 6, 6,
            BlockKind::Paragraph);

        check(plan.has_value(),
              "Paragraph conversion rejected");

        check(plan->source == "<u>Chapter</u>",
              "Paragraph conversion lost underline");
    }

    // Format multiple selected paragraphs.
    {
        auto plan = planParagraphStyle(
            "First\n**Second**\nThird",
            1, 17, BlockKind::Quote);

        check(plan.has_value(),
              "Multiline formatting rejected");

        check(plan->source ==
              "> First\n> **Second**\nThird",
              "Incorrect paragraph range formatted");

        check(plan->start == 3 &&
              plan->end == 21,
              "Multiline selection misplaced");
    }

    // Establish a paragraph style before typing.
    {
        auto plan = planParagraphStyle(
            "", 0, 0, BlockKind::Heading);

        check(plan.has_value(),
              "Empty paragraph formatting rejected");

        check(plan->source == "# " &&
              plan->start == 2 &&
              plan->end == 2,
              "Empty heading initialization failed");
    }

    // Reapplying the same paragraph style
    // must not duplicate formatting markers.
    {
        auto plan = planParagraphStyle(
            "# Chapter", 4, 4,
            BlockKind::Heading);

        check(plan.has_value() &&
              plan->source == "# Chapter",
              "Duplicate heading marker");
    }


    // Paragraph control illumination follows
    // the caret and the complete selection.

    check(
        selectedParagraphKind(
            "# Chapter\nParagraph", 4, 4)
            == BlockKind::Heading,
        "Heading selection not detected");

    check(
        selectedParagraphKind(
            "## First\n## Second", 0, 18)
            == BlockKind::Subheading,
        "Shared paragraph style not detected");

    check(
        !selectedParagraphKind(
            "# Chapter\nParagraph", 0, 19),
        "Mixed paragraph selection detected as uniform");

    check(
        selectedParagraphKind(
            "# Chapter\nParagraph", 0, 10)
            == BlockKind::Heading,
        "Selection included an untouched paragraph");

    check(
        selectedParagraphKind("", 0, 0)
            == BlockKind::Paragraph,
        "Empty paragraph style not detected");

    check(
        selectedParagraphKind("# ", 2, 2)
            == BlockKind::Heading,
        "Empty heading style not detected");


    // Recognize both kinds of lists.

    check(
        paragraphKind("- Notebook") ==
            BlockKind::ListItem,
        "Bullet recognition failed");

    check(
        paragraphKind("12. Notebook") ==
            BlockKind::OrderedListItem,
        "Numbered list recognition failed");

    check(
        paragraphKind("12.Notebook") ==
            BlockKind::Paragraph,
        "Ordinary text detected as list");

    // Continue a bulleted list.
    {
        auto plan = planListReturn(
            "- Notebook", 10);

        check(plan.has_value(),
              "Bullet continuation rejected");

        check(plan->source ==
              "- Notebook\n- ",
              "Bullet continuation failed");

        check(plan->cursor == 13,
              "Bullet caret misplaced");
    }

    // Continue a numbered list and renumber
    // the subsequent items.
    {
        auto plan = planListReturn(
            "1. First\n2. Second", 8);

        check(plan.has_value(),
              "Numbered continuation rejected");

        check(plan->source ==
              "1. First\n2. \n3. Second",
              "Numbered continuation failed");

        check(plan->cursor == 12,
              "Numbered caret misplaced");
    }

    // Exit an empty list item.

    for (const std::string source :
         {"- ", "2. ", "12. "}) {

        auto plan = planListReturn(
            source, source.size());

        check(plan.has_value(),
              "Empty list exit rejected");

        check(plan->source.empty() &&
              plan->cursor == 0,
              "Empty list exit failed");
    }

    // Preserve inline formatting when splitting.

    {
        auto plan = planListReturn(
            "- **abcd**", 6);

        check(plan.has_value(),
              "Formatted bullet split rejected");

        check(plan->source ==
              "- **ab**\n- **cd**",
              "Split bullet lost formatting");
    }

    // Account for changing marker lengths.

    {
        auto plan = normalizeOrderedListAt(
            "8. First\n8. Second\n8. Third",
            26);

        check(plan.has_value(),
              "List normalization rejected");

        check(plan->source ==
              "8. First\n9. Second\n10. Third",
              "Number transition failed");

        check(plan->cursor == 27,
              "Number transition misplaced caret");
    }

    // Preserve unrelated lists and paragraphs.

    {
        auto plan = normalizeOrderedListAt(
            "1. First\n1. Second\n\n7. Other",
            4);

        check(plan.has_value(),
              "List normalization failed");

        check(plan->source ==
              "1. First\n2. Second\n\n7. Other",
              "Unrelated list changed");
    }

    // Convert an ordinary paragraph to
    // a numbered list item.

    {
        auto plan = planParagraphStyle(
            "Notebook", 4, 4,
            BlockKind::OrderedListItem);

        check(plan.has_value(),
              "Ordered paragraph conversion failed");

        check(plan->source == "1. Notebook",
              "Ordered paragraph marker missing");
    }


    // Convert multiple selected paragraphs
    // into one sequential numbered list.

    {
        const std::string source =
            "Notebook\nCompass\nLetter";

        auto plan = planListParagraphStyle(
            source, 0, source.size(),
            BlockKind::OrderedListItem);

        check(plan.has_value(),
              "Numbered conversion rejected");

        check(plan->source ==
              "1. Notebook\n2. Compass\n3. Letter",
              "List numbering failed");

        check(plan->start == 3 &&
              plan->end == plan->source.size(),
              "Numbered selection misplaced");
    }

    // Extend an existing numbered list.

    {
        const std::string source =
            "8. Notebook\nCompass\nLetter";

        auto plan = planListParagraphStyle(
            source,
            source.find("Compass"),
            source.size(),
            BlockKind::OrderedListItem);

        check(plan.has_value(),
              "List extension rejected");

        check(plan->source ==
              "8. Notebook\n9. Compass\n10. Letter",
              "Extended numbering failed");

        check(plan->end == plan->source.size(),
              "Extended selection misplaced");
    }

    // Preserve caret positions beyond a list
    // whose numbering changes its source length.

    {
        const std::string source =
            "9. First\n9. Second\nPlain";

        auto plan = normalizeOrderedListAt(
            source, source.size(), 0);

        check(plan.has_value(),
              "Number normalization rejected");

        check(plan->source ==
              "9. First\n10. Second\nPlain",
              "Number normalization failed");

        check(plan->cursor == plan->source.size(),
              "Caret after list misplaced");
    }

    check(
        caretInsideList("1. First", 8),
        "Numbered list caret not detected");

    check(
        caretInsideList("- First", 7),
        "Bullet list caret not detected");

    check(
        !caretInsideList("Normal text", 5),
        "Ordinary paragraph detected as list");

    // Projection does not alter the source.

    check(visualText(
        "# Chapter\n**Bold** and *italic*")
        == "Chapter\nBold and italic",
        "Unexpected visual projection");

    std::cout
        << "All visual editing tests passed.\n";
}
