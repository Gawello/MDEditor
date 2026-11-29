#pragma once

// The YAML Obsidian writes for .base files, Qt-free: block mappings and sequences, plain and quoted scalars,
// flow lists and maps, literal (|) and folded (>) blocks, comments. Values come back as json::Value (scalars
// typed like YAML: numbers, true/false, null). Writing follows Obsidian's style: two-space indents, sequences
// under their key's indentation plus two, scalars quoted only when they would read differently.

#include "markdown/JsonCanvas.h"

#include <optional>
#include <string>
#include <string_view>

namespace yaml {

std::optional<json::Value> parse(std::u16string_view text, std::u16string *error = nullptr);
std::u16string write(const json::Value &value);

} // namespace yaml
