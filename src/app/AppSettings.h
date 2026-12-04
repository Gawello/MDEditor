#pragma once

#include <QColor>
#include <QObject>
#include <QStringList>
#include <QVariant>

// Application preferences, persisted in QSettings. Every change emits changed(key), so open
// windows and editors can apply it live.
class AppSettings : public QObject {
    Q_OBJECT

public:
    static AppSettings &instance();

    static constexpr auto themeKey = "appearance/theme";
    static constexpr auto languageKey = "appearance/language"; // "en", "pl"; absent: the system's
    static constexpr auto fontFamilyKey = "editor/fontFamily";
    static constexpr auto fontSizeKey = "editor/fontSize";
    static constexpr auto monoFontFamilyKey = "editor/monoFontFamily";       // code; empty: the system's
    static constexpr auto interfaceFontFamilyKey = "appearance/interfaceFont"; // menus, panels; empty: the system's
    static constexpr auto accentKey = "appearance/accent"; // "#rrggbb"; empty: the theme's
    static constexpr auto readableWidthKey = "editor/readableWidth";
    static constexpr auto indentSizeKey = "editor/indentSize";
    static constexpr auto indentWithTabsKey = "editor/indentWithTabs"; // Tab inserts a tab (else spaces)
    static constexpr auto attachmentsFolderKey = "editor/attachmentsFolder";
    static constexpr auto fallbackEncodingKey = "editor/fallbackEncoding";
    static constexpr auto autoPairBracketsKey = "editor/autoPairBrackets";
    static constexpr auto autoPairMarkdownKey = "editor/autoPairMarkdown";
    static constexpr auto convertPastedHtmlKey = "editor/convertPastedHtml";
    static constexpr auto deleteToKey = "files/deleteTo";           // "system" (trash), "folder" (.trash), "permanent"
    static constexpr auto confirmDeleteKey = "files/confirmDelete"; // ask before deleting
    static constexpr auto slashCommandsKey = "editor/slashCommands";
    static constexpr auto lineNumbersKey = "editor/lineNumbers";
    static constexpr auto indentGuidesKey = "editor/indentGuides"; // lines under nested list items
    // Obsidian's "Properties in document": "visible" (in a box), "hidden", "source" (plain YAML).
    static constexpr auto propertiesInDocumentKey = "editor/propertiesInDocument";
    static constexpr auto strictLineBreaksKey = "editor/strictLineBreaks"; // off: a line break shows as one when rendered
    static constexpr auto remoteImagesKey = "editor/remoteImages"; // fetch ![](https://…) images
    static constexpr auto inlineTitleKey = "editor/inlineTitle";
    // Comma-separated dictionary codes ("pl_PL,en_US"); empty: no spell checking; absent: the default.
    static constexpr auto spellLanguagesKey = "spell/languages";
    static constexpr auto bookmarksKey = "bookmarks"; // absolute paths, in the user's order
    static constexpr auto formatOnSaveKey = "format/onSave";
    static constexpr auto enabledPluginsKey = "plugins/enabled";
    static constexpr auto driveFolderKey = "drive/folder";
    static constexpr auto driveMountPointKey = "drive/mountPoint";
    static constexpr auto driveConnectOnStartKey = "drive/connectOnStart";
    static constexpr auto driveRclonePathKey = "drive/rclonePath"; // empty: rclone from PATH
    static constexpr auto driveMountPidKey = "drive/mountPid";
    // Daily notes and templates; folders are relative to the open folder.
    static constexpr auto dailyFolderKey = "notes/dailyFolder";
    static constexpr auto dailyFormatKey = "notes/dailyFormat";     // moment.js tokens, like Obsidian
    static constexpr auto dailyTemplateKey = "notes/dailyTemplate"; // a note used as the template
    static constexpr auto templatesFolderKey = "notes/templatesFolder";
    static constexpr auto updateLinksKey = "notes/updateLinks"; // after a rename or move: "ask", "always", "never"
    static constexpr auto linkFormatKey = "notes/linkFormat";   // new links: "shortest", "relative", "absolute"
    static constexpr auto startupKey = "notes/startup";         // "session", "new", "daily", "file"
    static constexpr auto startupFileKey = "notes/startupFile"; // for "file", relative to the open folder
    static constexpr auto wikiLinksKey = "notes/wikiLinks";     // new links as [[wiki]] (else Markdown)
    static constexpr auto excludedKey = "notes/excluded"; // one folder or pattern per line, relative to the root
    static constexpr auto newNoteLocationKey = "notes/newNoteLocation"; // "root", "current", "folder"
    static constexpr auto newNoteFolderKey = "notes/newNoteFolder";     // for "folder", relative to the root
    static constexpr auto attachmentLocationKey = "editor/attachmentLocation"; // "subfolder", "same", "root"
    static constexpr auto snapshotsKey = "notes/snapshots";              // version history on/off
    static constexpr auto snapshotMinutesKey = "notes/snapshotMinutes"; // at most one copy per note this often
    static constexpr auto snapshotDaysKey = "notes/snapshotDays";       // kept this long
    // Property types chosen by the user (JSON: lower-case key -> "text", "multitext", "number", ...), for every note.
    static constexpr auto propertyTypesKey = "notes/propertyTypes";
    static constexpr auto checkUpdatesOnStartKey = "updates/checkOnStart";
    static constexpr auto lastUpdateCheckKey = "updates/lastCheck"; // UTC
    static constexpr auto skippedUpdateKey = "updates/skippedVersion";

    QString theme() const { return value(themeKey, QStringLiteral("system")).toString(); }
    QString fontFamily() const { return value(fontFamilyKey).toString(); } // empty: system default
    qreal fontSize() const { return value(fontSizeKey, 12.0).toReal(); }
    QString monoFontFamily() const { return value(monoFontFamilyKey).toString(); }
    QString interfaceFontFamily() const { return value(interfaceFontFamilyKey).toString(); }
    QColor accent() const { return QColor(value(accentKey).toString()); } // invalid: the theme's
    int readableWidth() const { return value(readableWidthKey, 100).toInt(); } // characters, 0 = full width
    int indentSize() const { return value(indentSizeKey, 4).toInt(); }
    bool indentWithTabs() const { return value(indentWithTabsKey, false).toBool(); }
    QString attachmentsFolder() const { return value(attachmentsFolderKey, QStringLiteral("assets")).toString(); }
    // For files that aren't valid UTF-8 and have no byte order mark.
    QString fallbackEncoding() const;
    bool formatOnSave() const { return value(formatOnSaveKey, false).toBool(); }
    bool autoPairBrackets() const { return value(autoPairBracketsKey, true).toBool(); }
    bool autoPairMarkdown() const { return value(autoPairMarkdownKey, true).toBool(); }
    bool convertPastedHtml() const { return value(convertPastedHtmlKey, true).toBool(); }
    QString deleteTo() const { return value(deleteToKey, QStringLiteral("system")).toString(); }
    bool confirmDelete() const { return value(confirmDeleteKey, true).toBool(); }
    bool slashCommands() const { return value(slashCommandsKey, true).toBool(); }
    bool lineNumbers() const { return value(lineNumbersKey, false).toBool(); }
    bool indentGuides() const { return value(indentGuidesKey, true).toBool(); }
    QString propertiesInDocument() const { return value(propertiesInDocumentKey, QStringLiteral("visible")).toString(); }
    bool strictLineBreaks() const { return value(strictLineBreaksKey, false).toBool(); }
    bool remoteImages() const { return value(remoteImagesKey, true).toBool(); }
    bool inlineTitle() const { return value(inlineTitleKey, true).toBool(); }
    QString dailyFolder() const { return value(dailyFolderKey).toString(); }
    QString dailyFormat() const { return value(dailyFormatKey, QStringLiteral("YYYY-MM-DD")).toString(); }
    QString dailyTemplate() const { return value(dailyTemplateKey).toString(); }
    QString templatesFolder() const { return value(templatesFolderKey, QStringLiteral("templates")).toString(); }
    QString updateLinks() const { return value(updateLinksKey, QStringLiteral("ask")).toString(); }
    QString linkFormat() const { return value(linkFormatKey, QStringLiteral("shortest")).toString(); }
    QString startup() const { return value(startupKey, QStringLiteral("session")).toString(); }
    QString startupFile() const { return value(startupFileKey).toString(); }
    bool wikiLinks() const { return value(wikiLinksKey, true).toBool(); }
    bool snapshots() const { return value(snapshotsKey, true).toBool(); }
    QString newNoteLocation() const { return value(newNoteLocationKey, QStringLiteral("root")).toString(); }
    QString newNoteFolder() const { return value(newNoteFolderKey).toString(); }
    QString attachmentLocation() const { return value(attachmentLocationKey, QStringLiteral("subfolder")).toString(); }
    QStringList excluded() const { return value(excludedKey).toString().split(u'\n', Qt::SkipEmptyParts); }
    int snapshotMinutes() const { return value(snapshotMinutesKey, 5).toInt(); }
    int snapshotDays() const { return value(snapshotDaysKey, 7).toInt(); }
    bool checkUpdatesOnStart() const { return value(checkUpdatesOnStartKey, false).toBool(); } // off: asks GitHub
    QStringList enabledPlugins() const { return value(enabledPluginsKey).toStringList(); }

    // External formatter command line for a language (empty: auto-detect / built-in).
    QString formatterCommand(const QString &language) const;
    void setFormatterCommand(const QString &language, const QString &command);

    QVariant value(const QString &key, const QVariant &defaultValue = {}) const;
    void setValue(const QString &key, const QVariant &value);

signals:
    void changed(const QString &key);

private:
    AppSettings() = default;
};
