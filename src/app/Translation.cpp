#include "app/Translation.h"

#include "app/AppSettings.h"

#include <QCoreApplication>
#include <QHash>
#include <QLibraryInfo>
#include <QLocale>
#include <QMutex>
#include <QRegularExpression>
#include <QTranslator>

namespace Translation {

namespace {

// Remembers translated text → source text, for source().
struct Sources {
    QMutex mutex;
    QHash<QString, QString> plain;
    QList<std::pair<QRegularExpression, QString>> patterns; // translations with %1…: their source
};

Sources &sources()
{
    static Sources *instance = new Sources; // never destroyed: tr() may run in a detached thread at exit
    return *instance;
}

class RecordingTranslator : public QTranslator {
public:
    using QTranslator::QTranslator;

    QString translate(const char *context, const char *sourceText, const char *disambiguation = nullptr,
                      int n = -1) const override
    {
        const QString translated = QTranslator::translate(context, sourceText, disambiguation, n);
        if (translated.isEmpty())
            return translated;
        Sources &all = sources();
        const QMutexLocker lock(&all.mutex);
        if (all.plain.contains(translated))
            return translated;
        const QString original = QString::fromUtf8(sourceText);
        all.plain.insert(translated, original);
        static const QRegularExpression argument(QStringLiteral("%(\\d)"));
        if (translated.contains(argument)) {
            // The text around each %1 matched literally, each %1 as a named group.
            QString pattern = QStringLiteral("^");
            qsizetype from = 0;
            for (const QRegularExpressionMatch &match : argument.globalMatch(translated)) {
                pattern += QRegularExpression::escape(translated.mid(from, match.capturedStart() - from));
                pattern += QStringLiteral("(?<a%1>.*?)").arg(match.captured(1));
                from = match.capturedEnd();
            }
            pattern += QRegularExpression::escape(translated.mid(from)) + u'$';
            all.patterns.append({QRegularExpression(pattern), original});
        }
        return translated;
    }
};

QList<QTranslator *> &installed()
{
    static auto *list = new QList<QTranslator *>;
    return *list;
}

} // namespace

QStringList available()
{
    return {QStringLiteral("en"), QStringLiteral("pl")};
}

QString nativeName(const QString &code)
{
    if (code == u"pl")
        return QStringLiteral("Polski");
    return QStringLiteral("English");
}

QString current()
{
    const QString chosen = AppSettings::instance().value(QLatin1String(AppSettings::languageKey)).toString();
    if (available().contains(chosen))
        return chosen;
    for (const QString &language : QLocale::system().uiLanguages()) {
        const QString code = language.section(u'-', 0, 0).section(u'_', 0, 0).toLower();
        if (code == u"en" || available().contains(code))
            return code;
    }
    return QStringLiteral("en");
}

void install(QCoreApplication &app, const QString &code)
{
    uninstall(app);
    const QString language = code.isEmpty() ? current() : code;
    // English is the source language, but its plural forms ("%n word(s)") come from a translation too.
    auto *own = new RecordingTranslator(&app);
    if (own->load(QStringLiteral(":/translations/mdeditor_%1.qm").arg(language))) {
        QCoreApplication::installTranslator(own);
        installed() << own;
    } else {
        delete own;
    }
    if (language == u"en")
        return;
    // Qt's own texts (standard buttons, file dialogs), when Qt's translations are installed.
    auto *qt = new QTranslator(&app);
    if (qt->load(QLocale(language), QStringLiteral("qtbase"), QStringLiteral("_"),
                 QLibraryInfo::path(QLibraryInfo::TranslationsPath))) {
        QCoreApplication::installTranslator(qt);
        installed() << qt;
    } else {
        delete qt;
    }
}

void uninstall(QCoreApplication &app)
{
    Q_UNUSED(app);
    for (QTranslator *translator : std::as_const(installed())) {
        QCoreApplication::removeTranslator(translator);
        delete translator;
    }
    installed().clear();
}

QString source(const QString &text)
{
    Sources &all = sources();
    const QMutexLocker lock(&all.mutex);
    if (const auto found = all.plain.constFind(text); found != all.plain.constEnd())
        return *found;
    for (const auto &[pattern, original] : std::as_const(all.patterns)) {
        const QRegularExpressionMatch match = pattern.match(text);
        if (!match.hasMatch())
            continue;
        QString result = original;
        for (int i = 1; i <= 9; ++i) {
            const QString name = QStringLiteral("a%1").arg(i);
            if (pattern.namedCaptureGroups().contains(name))
                result.replace(u'%' + QString::number(i), match.captured(name));
        }
        return result;
    }
    return text;
}

} // namespace Translation
