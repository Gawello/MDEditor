#pragma once

#include <functional>
#include <optional>
#include <string>
#include <string_view>

// Changing where a note's links point (after a file was renamed or moved): each local link is offered to a
// callback, which may give a new target; the "#heading" and "|alias" parts, the link's kind and everything
// else in the text stay as they were. Links in code, math and comments are left alone.
namespace md {

struct LinkToRewrite {
    std::u16string target; // as written, without "#anchor": "Note", "sub/x.md", "../a%20b.md"
    bool wiki = false;
    bool embed = false;
    bool angle = false; // a Markdown link written as (<path with spaces>)
    std::u16string anchor; // after '#', as written; empty without one
};

// The new target as it is to be written, or nothing to leave the link.
using LinkRewriter = std::function<std::optional<std::u16string>(const LinkToRewrite &link)>;

std::u16string rewriteLinks(std::u16string_view text, const LinkRewriter &rewrite);

// The same for the "#anchor" part (a heading renamed): the callback gets every link with an anchor, [[#Heading]]
// in the same note too (its target empty), and gives the new anchor, or nothing to leave it.
std::u16string rewriteAnchors(std::u16string_view text, const LinkRewriter &rewrite);

// A tag renamed everywhere in a note: #old and its nested #old/child in the text (not in code), and in the front
// matter's tags (any of its list forms). Case-insensitive, like Obsidian's tags; everything else stays byte for byte.
std::u16string renameTag(std::u16string_view text, std::u16string_view from, std::u16string_view to);

} // namespace md
