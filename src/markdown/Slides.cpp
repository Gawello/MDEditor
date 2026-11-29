#include "markdown/Slides.h"

#include "markdown/BlockParser.h"

#include <optional>

namespace md {

namespace {

std::u16string_view trimmed(std::u16string_view text)
{
    while (!text.empty() && (text.front() == u' ' || text.front() == u'\t'))
        text.remove_prefix(1);
    while (!text.empty() && (text.back() == u' ' || text.back() == u'\t' || text.back() == u'\r'))
        text.remove_suffix(1);
    return text;
}

bool isSeparator(std::u16string_view line)
{
    line = trimmed(line);
    if (line.size() < 3)
        return false;
    for (char16_t c : line) {
        if (c != u'-')
            return false;
    }
    return true;
}

} // namespace

std::vector<Slide> splitSlides(std::u16string_view note)
{
    std::vector<std::u16string_view> lines;
    for (size_t start = 0;;) {
        const size_t end = note.find(u'\n', start);
        lines.push_back(note.substr(start, end == std::u16string_view::npos ? std::u16string_view::npos : end - start));
        if (end == std::u16string_view::npos)
            break;
        start = end + 1;
    }

    std::vector<Slide> slides;
    BlockState state;
    int first = 0;
    BlockType previousType = BlockType::Blank;
    const auto finish = [&](int last) {
        Slide slide;
        slide.firstLine = first;
        slide.lastLine = last;
        for (int i = first; i <= last; ++i) {
            slide.text += lines[size_t(i)];
            if (i < last)
                slide.text += u'\n';
        }
        // Blank lines around the separators aren't content.
        const size_t begin = slide.text.find_first_not_of(u"\n \t\r");
        if (begin == std::u16string::npos)
            return; // an empty slide (two separators in a row, a trailing one)
        slide.text.erase(0, begin);
        slide.text.erase(slide.text.find_last_not_of(u"\n \t\r") + 1);
        slides.push_back(std::move(slide));
    };
    for (size_t i = 0; i < lines.size(); ++i) {
        const std::optional<std::u16string_view> next =
            i + 1 < lines.size() ? std::optional(lines[i + 1]) : std::nullopt;
        const LineResult result = parseLine(lines[i], state, next, i == 0);
        const BlockState before = state;
        const BlockType above = previousType;
        previousType = result.info.type;
        state = result.next;
        if (isFrontmatterType(result.info.type)) {
            first = int(i) + 1; // the front matter belongs to no slide
            continue;
        }
        if (before.inFence() || result.info.type == BlockType::FenceOpen || !isSeparator(lines[i]))
            continue;
        if (above == BlockType::Paragraph && int(i) != first)
            continue; // "Title\n---" is a setext heading
        finish(int(i) - 1);
        first = int(i) + 1;
    }
    finish(int(lines.size()) - 1);
    if (slides.empty())
        slides.push_back({0, int(lines.size()) - 1, {}});
    return slides;
}

int slideAt(const std::vector<Slide> &slides, int line)
{
    int result = 0;
    for (size_t i = 0; i < slides.size(); ++i) {
        if (slides[i].firstLine <= line)
            result = int(i);
    }
    return result;
}

} // namespace md
