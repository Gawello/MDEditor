#pragma once

#include "markdown/Frontmatter.h"

#include <QString>
#include <optional>

// The types of properties (Obsidian keeps them per vault in types.json; here they apply to every note), stored in
// AppSettings::propertyTypesKey under Obsidian's names.
namespace PropertyTypes {

std::optional<md::PropertyType> assigned(const QString &key);
void assign(const QString &key, md::PropertyType type);
// Assigned, else worked out from the value.
md::PropertyType typeOf(const md::FrontmatterProperty &property);

QString name(md::PropertyType type);                     // "text", "multitext", "number", ... (Obsidian's)
std::optional<md::PropertyType> fromName(const QString &name);
QString label(md::PropertyType type);                    // "Text", "List", ... (translated)
QString glyph(md::PropertyType type);                    // a short symbol for the type button
inline constexpr md::PropertyType all[] = {md::PropertyType::Text,     md::PropertyType::List, md::PropertyType::Number,
                                           md::PropertyType::Checkbox, md::PropertyType::Date, md::PropertyType::DateTime,
                                           md::PropertyType::Tags};

} // namespace PropertyTypes
