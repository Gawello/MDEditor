#include "bases/BaseData.h"

#include "editor/MarkdownEditor.h"
#include "notes/PropertyTypes.h"

#include <QDateTime>
#include <QDir>
#include <QFileInfo>
#include <QSet>

namespace BaseData {

namespace {

double localMs(const QDateTime &time)
{
    if (!time.isValid())
        return 0;
    const QDateTime local = time.toLocalTime();
    const QDate d = local.date();
    const QTime t = local.time();
    return bases::dateFromParts(d.year(), d.month(), d.day(), t.hour(), t.minute(), t.second(), t.msec());
}

std::u16string typeName(md::PropertyType type)
{
    switch (type) {
    case md::PropertyType::Number: return u"number";
    case md::PropertyType::Checkbox: return u"checkbox";
    case md::PropertyType::Date: return u"date";
    case md::PropertyType::DateTime: return u"datetime";
    case md::PropertyType::List: return u"list";
    case md::PropertyType::Tags: return u"tags";
    case md::PropertyType::Text: return u"text";
    }
    return u"text";
}

} // namespace

Input snapshot(const NoteIndex &index, const QString &baseFile)
{
    Input input;
    input.root = index.root();
    input.files = index.files();
    input.notes = index.notes();
    input.baseFile = baseFile;
    QSet<QString> checked;
    for (const auto &note : std::as_const(input.notes)) {
        for (const md::FrontmatterProperty &property : note->frontmatter.properties) {
            const QString key = QString::fromStdU16String(property.key).toLower();
            if (input.types.contains(key) || checked.contains(key))
                continue;
            checked.insert(key);
            if (const auto type = PropertyTypes::assigned(key)) // else worked out from each value
                input.types.insert(key, *type);
        }
    }
    return input;
}

QString absolutePath(const QString &root, const std::u16string &relative)
{
    return QDir::cleanPath(QDir(root).filePath(QString::fromStdU16String(relative)));
}

std::shared_ptr<const bases::Context> build(const Input &input)
{
    auto context = std::make_shared<bases::Context>();
    const QDir root(input.root);
    const QDateTime now = QDateTime::currentDateTime();
    context->now = localMs(now);
    QHash<QString, int> byPath, byName;
    for (const QString &path : input.files) {
        const QFileInfo info(path);
        bases::File f;
        const QString relative = root.relativeFilePath(path);
        f.path = relative.toStdU16String();
        f.name = info.fileName().toStdU16String();
        const bool markdown = MarkdownEditor::isMarkdownFile(path);
        f.basename = info.completeBaseName().toStdU16String();
        const QString folder = QFileInfo(relative).path();
        f.folder = (folder == u'.' ? QString() : folder).toStdU16String();
        f.ext = info.suffix().toStdU16String();
        f.size = double(info.size());
        f.mtime = localMs(info.lastModified());
        f.ctime = localMs(info.birthTime().isValid() ? info.birthTime() : info.lastModified());
        if (const auto note = input.notes.value(path)) {
            for (const md::FrontmatterProperty &property : note->frontmatter.properties) {
                const QString key = QString::fromStdU16String(property.key).toLower();
                const md::PropertyType type = input.types.contains(key) ? input.types.value(key) : md::inferType(property);
                const bool list = md::isListType(type) || property.list;
                std::vector<std::u16string> values = property.values;
                if (type == md::PropertyType::Tags) {
                    for (std::u16string &v : values) {
                        if (!v.empty() && v[0] == u'#')
                            v.erase(0, 1);
                    }
                }
                f.properties.emplace_back(property.key, bases::propertyValue(values, list, typeName(type)));
            }
            f.tags = note->scan.tags;
            for (const md::NoteLink &link : note->scan.links)
                f.links.push_back(link.target);
        }
        const int index = int(context->files.size());
        byPath.insert(relative.toLower(), index);
        if (markdown)
            byPath.insert(QString(relative).chopped(info.suffix().size() + 1).toLower(), index);
        byName.insert((markdown ? info.completeBaseName() : info.fileName()).toLower(), index);
        if (!byName.contains(info.fileName().toLower()))
            byName.insert(info.fileName().toLower(), index);
        if (path == input.baseFile)
            context->thisFile = index;
        context->files.push_back(std::move(f));
    }
    // Links as Obsidian resolves them: a path from the root, or a name anywhere.
    std::vector<QString> folders;
    for (const bases::File &f : context->files)
        folders.push_back(QString::fromStdU16String(f.folder));
    context->resolve = [byPath, byName, folders](std::u16string_view target, int from) {
        QString t = QString::fromStdU16String(std::u16string(target)).section(u'#', 0, 0).section(u'|', 0, 0).trimmed();
        if (t.isEmpty())
            return -1;
        if (t.contains(u'/')) {
            // Relative to the linking note first, then from the root.
            if (from >= 0 && size_t(from) < folders.size()) {
                const QString relative = QDir::cleanPath(QDir(folders[size_t(from)]).filePath(t)).toLower();
                if (byPath.contains(relative))
                    return byPath.value(relative);
            }
            return byPath.value(QDir::cleanPath(t).toLower(), -1);
        }
        return byName.value(t.toLower(), byName.value(QFileInfo(t).completeBaseName().toLower(), -1));
    };
    context->resolveLinks();
    return context;
}

} // namespace BaseData
