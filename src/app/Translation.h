#pragma once

#include <QString>
#include <QStringList>

class QCoreApplication;

// The user interface language: English (the source texts) or a translation shipped as a Qt resource
// (`:/translations/mdeditor_<code>.qm`, made from `translations/*.ts` by tools/update_translations.sh).
// English has a translation too, with only the plural forms of "%n word(s)" texts.
namespace Translation {

// The language codes there are translations for, "en" first.
QStringList available();
// What a code is called in its own language ("Polski").
QString nativeName(const QString &code);
// The language to use: the Settings choice (`appearance/language`), else the system's first UI language that
// has a translation, else "en".
QString current();
// Installs the translators for current() (MDEditor's and Qt's own dialogs). Call once, before any window.
// `code` overrides the setting (tests).
void install(QCoreApplication &app, const QString &code = {});
void uninstall(QCoreApplication &app);

// The English source of a translated text, with its %1… arguments filled in as in `text`; `text` itself when
// it isn't a translation. Command ids (hotkeys) are made from these, so they stay the same in every language.
QString source(const QString &text);

} // namespace Translation
