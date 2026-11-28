#pragma once

#include <string>
#include <string_view>
#include <vector>

// The YAML front matter as Obsidian's typed properties: read, and changed one property at a time with everything
// else in the note kept byte for byte. Qt-free.
namespace md {

enum class PropertyType { Text, List, Number, Checkbox, Date, DateTime, Tags };

struct FrontmatterProperty {
    std::u16string key;
    std::vector<std::u16string> values; // a scalar: one value (maybe empty); a list: its items
    bool list = false;
    bool inlineList = false; // written as "[a, b]"
    bool quoted = false;     // a quoted scalar: text, even when it reads as a number
    bool complex = false;    // a nested map, a block or multi-line scalar: shown, never rewritten
    int line = 0;            // the key's line
    int lastLine = 0;        // its last line (list items, continuation lines)
};

struct Frontmatter {
    bool present = false; // "---" on the first line and a closing "---" / "..."
    bool broken = false;  // "---" on the first line but never closed: not changed
    int closeLine = -1;
    std::vector<FrontmatterProperty> properties;

    const FrontmatterProperty *find(std::u16string_view key) const;
};

Frontmatter parseFrontmatter(std::u16string_view text);

bool isListType(PropertyType type);
// The type a property shows with when none was chosen: tags/aliases by name, a list, then true/false, a number,
// a date & time, a date, else text (quoted values are text).
PropertyType inferType(const FrontmatterProperty &property);
// Whether the type's editor shows the values as they are (a number for Number, ...). Lists fit only list types;
// a single value fits them too.
bool fits(PropertyType type, const FrontmatterProperty &property);
// The values as the type's editor shows them: a list joined for text, its first value that fits for the others.
std::vector<std::u16string> convertValues(PropertyType type, const FrontmatterProperty &property);
bool isNumber(std::u16string_view value);
bool isDate(std::u16string_view value);     // 2024-05-01
bool isDateTime(std::u16string_view value); // 2024-05-01T10:30 (seconds optional)

// One value as YAML: plain unless it would be misread, else double-quoted. `typed`: a number, true/false or a
// date may stay plain (it is one); for text they are quoted. `inFlow`: inside "[...]", where commas need quotes.
std::u16string yamlValue(std::u16string_view value, bool typed, bool inFlow = false);

// Edits. Each returns the whole new text; a missing front matter is created at the top, a broken one is left
// alone (the text comes back unchanged). New lines use the line ending of the text's first line.
// Sets a property (replacing its lines, or adding it at the end): a list as "- item" lines (or "[a, b]" if it
// was written that way), a scalar as "key: value", empty values as "key:".
std::u16string setProperty(std::u16string_view text, std::u16string_view key, const std::vector<std::u16string> &values,
                           bool list, bool typed);
std::u16string removeProperty(std::u16string_view text, std::u16string_view key);
// Unchanged when `to` is empty or already taken.
std::u16string renameProperty(std::u16string_view text, std::u16string_view from, std::u16string_view to);
std::u16string sortProperties(std::u16string_view text, bool descending);
// Removes the whole front matter.
std::u16string clearProperties(std::u16string_view text);
// The property's lines as written (Copy), with their line endings.
std::u16string propertySource(std::u16string_view text, std::u16string_view key);
// Adds the properties of YAML lines ("key: value", lists below): existing keys are replaced.
std::u16string pasteProperties(std::u16string_view text, std::u16string_view yaml);

} // namespace md
