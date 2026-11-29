#pragma once

#include <string>
#include <string_view>
#include <vector>

namespace md {

// Obsidian's Slides: a note split into slides at lines holding only "---" (not under a paragraph line, where
// it underlines a setext heading). Front matter and code fences don't
// split; the front matter isn't part of any slide.
struct Slide {
    int firstLine = 0; // in the note, from 0
    int lastLine = 0;  // inclusive
    std::u16string text;
};

std::vector<Slide> splitSlides(std::u16string_view note);

// The slide holding `line` (from 0); 0 if it's before the first one.
int slideAt(const std::vector<Slide> &slides, int line);

} // namespace md
