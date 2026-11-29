#include "TestHarness.h"
#include "markdown/Slides.h"

using namespace md;

TEST_CASE(slides_split_at_rules)
{
    const auto slides = splitSlides(u"# One\n\ntext\n\n---\n\n# Two\n---\n\n## Three\n\n----\n");
    CHECK(slides.size() == 3);
    CHECK(slides[0].text == u"# One\n\ntext");
    CHECK(slides[0].firstLine == 0 && slides[0].lastLine == 3);
    CHECK(slides[1].text == u"# Two");
    CHECK(slides[2].text == u"## Three");
    CHECK(slides[2].firstLine == 8);
    CHECK(slideAt(slides, 0) == 0);
    CHECK(slideAt(slides, 4) == 0); // the separator itself
    CHECK(slideAt(slides, 6) == 1);
    CHECK(slideAt(slides, 11) == 2);
}

TEST_CASE(slides_keep_headings_fences_and_front_matter)
{
    // "Title\n---" is a setext heading, not a separator; rules in code don't split.
    const auto slides = splitSlides(u"---\ntags: [a]\n---\nTitle\n---\n\n```\n---\n```\n\n---\nlast");
    CHECK(slides.size() == 2);
    CHECK(slides[0].text == u"Title\n---\n\n```\n---\n```");
    CHECK(slides[0].firstLine == 3);
    CHECK(slides[1].text == u"last");
    // Empty slides (two separators in a row) are skipped; a note without separators is one slide.
    CHECK(splitSlides(u"a\n\n---\n\n---\n\nb").size() == 2);
    CHECK(splitSlides(u"just text").size() == 1);
    CHECK(splitSlides(u"").size() == 1);
}
