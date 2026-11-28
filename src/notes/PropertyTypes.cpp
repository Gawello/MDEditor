#include "notes/PropertyTypes.h"

#include "app/AppSettings.h"

#include <QCoreApplication>
#include <QJsonDocument>
#include <QJsonObject>

namespace PropertyTypes {

namespace {

QJsonObject stored()
{
    return QJsonDocument::fromJson(AppSettings::instance().value(AppSettings::propertyTypesKey).toString().toUtf8()).object();
}

} // namespace

std::optional<md::PropertyType> assigned(const QString &key)
{
    return fromName(stored().value(key.toLower()).toString());
}

void assign(const QString &key, md::PropertyType type)
{
    QJsonObject types = stored();
    types.insert(key.toLower(), name(type));
    AppSettings::instance().setValue(AppSettings::propertyTypesKey,
                                     QString::fromUtf8(QJsonDocument(types).toJson(QJsonDocument::Compact)));
}

md::PropertyType typeOf(const md::FrontmatterProperty &property)
{
    if (const auto type = assigned(QString::fromStdU16String(property.key)))
        return *type;
    return md::inferType(property);
}

QString name(md::PropertyType type)
{
    switch (type) {
    case md::PropertyType::Text:
        return QStringLiteral("text");
    case md::PropertyType::List:
        return QStringLiteral("multitext");
    case md::PropertyType::Number:
        return QStringLiteral("number");
    case md::PropertyType::Checkbox:
        return QStringLiteral("checkbox");
    case md::PropertyType::Date:
        return QStringLiteral("date");
    case md::PropertyType::DateTime:
        return QStringLiteral("datetime");
    case md::PropertyType::Tags:
        return QStringLiteral("tags");
    }
    return QStringLiteral("text");
}

std::optional<md::PropertyType> fromName(const QString &name)
{
    for (const md::PropertyType type : all) {
        if (PropertyTypes::name(type) == name)
            return type;
    }
    if (name == u"aliases") // Obsidian's own type for aliases: a list
        return md::PropertyType::List;
    return std::nullopt;
}

QString label(md::PropertyType type)
{
    switch (type) {
    case md::PropertyType::Text:
        return QCoreApplication::translate("PropertyTypes", "Text");
    case md::PropertyType::List:
        return QCoreApplication::translate("PropertyTypes", "List");
    case md::PropertyType::Number:
        return QCoreApplication::translate("PropertyTypes", "Number");
    case md::PropertyType::Checkbox:
        return QCoreApplication::translate("PropertyTypes", "Checkbox");
    case md::PropertyType::Date:
        return QCoreApplication::translate("PropertyTypes", "Date");
    case md::PropertyType::DateTime:
        return QCoreApplication::translate("PropertyTypes", "Date & Time");
    case md::PropertyType::Tags:
        return QCoreApplication::translate("PropertyTypes", "Tags");
    }
    return {};
}

QString glyph(md::PropertyType type)
{
    switch (type) {
    case md::PropertyType::Text:
        return QStringLiteral("Aa");
    case md::PropertyType::List:
        return QStringLiteral("≡"); // ≡
    case md::PropertyType::Number:
        return QStringLiteral("12");
    case md::PropertyType::Checkbox:
        return QStringLiteral("✓"); // ✓
    case md::PropertyType::Date:
        return QStringLiteral("▦"); // ▦
    case md::PropertyType::DateTime:
        return QStringLiteral("◷"); // ◷
    case md::PropertyType::Tags:
        return QStringLiteral("#");
    }
    return {};
}

} // namespace PropertyTypes
