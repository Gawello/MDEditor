#include "app/AppUri.h"

#include <QDir>
#include <QFileInfo>
#include <QUrl>
#include <QUrlQuery>

namespace AppUri {

bool isAppUri(const QString &text)
{
    return text.startsWith(QLatin1String("mdeditor:"), Qt::CaseInsensitive);
}

Action parse(const QString &uri, const QString &root)
{
    Action action;
    const QUrl url(uri);
    if (!isAppUri(uri) || !url.isValid())
        return action;
    // "mdeditor://open?…": the action is the host; "mdeditor:open?…" has it as the path.
    const QString verb = (url.host().isEmpty() ? url.path() : url.host()).toLower().remove(u'/');
    const QUrlQuery query(url);
    const auto value = [&query](const char *key) { return query.queryItemValue(QLatin1String(key), QUrl::FullyDecoded); };
    const auto resolve = [&root](QString name, bool absolute) {
        if (name.isEmpty())
            return QString();
        if (QFileInfo(name).suffix().isEmpty())
            name += QStringLiteral(".md");
        if (absolute || QDir::isAbsolutePath(name))
            return QDir::isAbsolutePath(name) ? QDir::cleanPath(name) : QString();
        return root.isEmpty() ? QString() : QDir::cleanPath(QDir(root).filePath(name));
    };
    if (verb == u"open") {
        QString target = value("path");
        const bool absolute = !target.isEmpty();
        if (target.isEmpty())
            target = value("file");
        // file=Note#Heading; a path may hold a '#' of its own.
        if (const qsizetype hash = absolute ? -1 : target.indexOf(u'#'); hash >= 0) {
            action.anchor = target.mid(hash + 1);
            target.truncate(hash);
        }
        action.path = resolve(target, absolute);
        action.kind = action.path.isEmpty() ? Action::Kind::Invalid : Action::Kind::Open;
    } else if (verb == u"new") {
        QString target = value("path");
        const bool absolute = !target.isEmpty();
        if (target.isEmpty())
            target = value("file");
        if (target.isEmpty())
            target = value("name");
        action.path = resolve(target, absolute);
        action.content = value("content");
        action.append = value("append") == u"true" || value("append") == u"1";
        action.kind = action.path.isEmpty() ? Action::Kind::Invalid : Action::Kind::New;
    } else if (verb == u"search") {
        action.query = value("query");
        action.kind = Action::Kind::Search;
    }
    return action;
}

QString openLink(const QString &path)
{
    QUrl url;
    url.setScheme(QStringLiteral("mdeditor"));
    url.setHost(QStringLiteral("open"));
    QUrlQuery query;
    // Spaces and the rest percent-encoded, so the link survives being pasted anywhere.
    query.addQueryItem(QStringLiteral("path"), QString::fromLatin1(QUrl::toPercentEncoding(QDir::fromNativeSeparators(path), "/")));
    url.setQuery(query.query(QUrl::FullyEncoded), QUrl::StrictMode);
    return url.toString(QUrl::FullyEncoded);
}

} // namespace AppUri
