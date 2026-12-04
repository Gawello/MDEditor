#include "app/SettingsDialog.h"
#include "app/Translation.h"

#include "app/CloudDrivePage.h"
#include "app/HotkeysPage.h"

#include "app/AppSettings.h"
#include "document/Encodings.h"
#include "spell/SpellChecker.h"
#include "format/FormatterRegistry.h"
#include "notes/Templates.h"
#include "plugins/PluginManager.h"
#include "theme/ThemeManager.h"

#include <QApplication>
#include <QCheckBox>
#include <QColorDialog>
#include <QComboBox>
#include <QDateTime>
#include <QDesktopServices>
#include <QDialogButtonBox>
#include <QDir>
#include <QDoubleSpinBox>
#include <QFontComboBox>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QIcon>
#include <QInputDialog>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QMessageBox>
#include <QPainter>
#include <QPixmap>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QScrollArea>
#include <QSpinBox>
#include <QStackedWidget>
#include <QUrl>
#include <QVBoxLayout>

namespace {

// Three dots showing a theme's background, text and accent colors.
QIcon swatch(const Theme &theme, const QPalette &fallback)
{
    QPixmap pixmap(48, 16);
    pixmap.fill(Qt::transparent);
    QPainter painter(&pixmap);
    painter.setRenderHint(QPainter::Antialiasing);
    const QColor colors[] = {
        theme.system ? fallback.color(QPalette::Base) : theme.base,
        theme.system ? fallback.color(QPalette::Text) : theme.text,
        theme.system ? fallback.color(QPalette::Highlight) : theme.accent,
    };
    for (int i = 0; i < 3; ++i) {
        painter.setPen(QPen(fallback.color(QPalette::Mid), 1));
        painter.setBrush(colors[i]);
        painter.drawEllipse(QRectF(2 + i * 15, 2, 12, 12));
    }
    return QIcon(pixmap);
}

QLabel *heading(const QString &text)
{
    auto *label = new QLabel(text);
    QFont font = label->font();
    font.setPointSizeF(font.pointSizeF() * 1.3);
    font.setBold(true);
    label->setFont(font);
    return label;
}

QLabel *hint(const QString &text)
{
    auto *label = new QLabel(text);
    label->setWordWrap(true);
    label->setForegroundRole(QPalette::PlaceholderText);
    return label;
}

} // namespace

SettingsDialog::SettingsDialog(CloudDrive *drive, QWidget *parent)
    : QDialog(parent)
    , m_sections(new QListWidget(this))
    , m_pages(new QStackedWidget(this))
{
    setWindowTitle(tr("Settings"));
    resize(760, 520);

    m_sections->setFixedWidth(170);
    m_sections->setFrameShape(QFrame::NoFrame);
    m_sections->setStyleSheet(QStringLiteral("QListWidget { background: transparent; outline: 0; }"
                                             "QListWidget::item { padding: 6px 10px; border-radius: 5px; }"
                                             // Styling the item drops the style's own selection background, but
                                             // not the selected text color: white on white without this.
                                             "QListWidget::item:selected { background: palette(highlight);"
                                             " color: palette(highlighted-text); }"));
    connect(m_sections, &QListWidget::currentRowChanged, m_pages, &QStackedWidget::setCurrentIndex);

    addPage(QStringLiteral("Appearance"), tr("Appearance"), createAppearancePage());
    addPage(QStringLiteral("Editor"), tr("Editor"), createEditorPage());
    addPage(QStringLiteral("Formatting"), tr("Formatting"), createFormattingPage());
    addPage(QStringLiteral("Notes"), tr("Notes"), createNotesPage());
    addPage(QStringLiteral("Hotkeys"), tr("Hotkeys"), new HotkeysPage);
    addPage(QStringLiteral("Google Drive"), tr("Google Drive"), new CloudDrivePage(drive));
    addPage(QStringLiteral("Plugins"), tr("Plugins"), createPluginsPage());
    addPage(QStringLiteral("Updates"), tr("Updates"), createUpdatesPage());
    m_sections->setCurrentRow(0);

    auto *buttons = new QDialogButtonBox(QDialogButtonBox::Close, this);
    connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::close);

    auto *content = new QHBoxLayout;
    content->addWidget(m_sections);
    content->addWidget(m_pages, 1);

    auto *layout = new QVBoxLayout(this);
    layout->addLayout(content, 1);
    layout->addWidget(buttons);
}

void SettingsDialog::addPage(const QString &id, const QString &title, QWidget *page)
{
    auto *item = new QListWidgetItem(title, m_sections);
    item->setData(Qt::UserRole, id);
    // Scrolled: long pages (Notes, Appearance) would otherwise make the dialog taller than small screens.
    auto *scroll = new QScrollArea(m_pages);
    scroll->setWidgetResizable(true);
    scroll->setFrameShape(QFrame::NoFrame);
    scroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    scroll->setWidget(page);
    m_pages->addWidget(scroll);
}

void SettingsDialog::showPage(const QString &id)
{
    for (int i = 0; i < m_sections->count(); ++i) {
        if (m_sections->item(i)->data(Qt::UserRole).toString() == id)
            m_sections->setCurrentRow(i);
    }
}

QWidget *SettingsDialog::createNotesPage()
{
    auto *page = new QWidget;
    auto *layout = new QVBoxLayout(page);
    layout->addWidget(heading(tr("Daily notes")));
    auto *form = new QFormLayout;
    const auto field = [&](const char *key, const QString &value, const QString &placeholder) {
        auto *edit = new QLineEdit(value, page);
        edit->setPlaceholderText(placeholder);
        const QString name = QString::fromLatin1(key);
        connect(edit, &QLineEdit::editingFinished, this,
                [edit, name] { AppSettings::instance().setValue(name, edit->text().trimmed()); });
        return edit;
    };
    AppSettings &settings = AppSettings::instance();
    form->addRow(tr("Folder"), field(AppSettings::dailyFolderKey, settings.dailyFolder(), tr("the open folder")));
    QLineEdit *format = field(AppSettings::dailyFormatKey, settings.dailyFormat(), QStringLiteral("YYYY-MM-DD"));
    auto *preview = new QLabel(page);
    preview->setForegroundRole(QPalette::PlaceholderText);
    const auto updatePreview = [format, preview] {
        const QString pattern = format->text().trimmed().isEmpty() ? QStringLiteral("YYYY-MM-DD") : format->text();
        preview->setText(tr("Today: %1.md").arg(Templates::formatDate(QDateTime::currentDateTime(), pattern)));
    };
    connect(format, &QLineEdit::textChanged, this, updatePreview);
    updatePreview();
    form->addRow(tr("Date format"), format);
    form->addRow(QString(), preview);
    form->addRow(tr("Template"), field(AppSettings::dailyTemplateKey, settings.dailyTemplate(),
                                       tr("none, e.g. templates/Daily.md")));
    layout->addLayout(form);
    layout->addWidget(hint(tr("File → Open Today's Note (Ctrl+Shift+D) opens the note for today, creating it from the "
                              "template if needed. Formats use Obsidian's tokens: YYYY, MM, DD, dddd, HH, mm; text in "
                              "[brackets] is kept as is.")));

    layout->addWidget(heading(tr("New notes")));
    auto *placement = new QFormLayout;
    auto *location = new QComboBox(page);
    location->addItem(tr("The open folder"), QStringLiteral("root"));
    location->addItem(tr("The current note's folder"), QStringLiteral("current"));
    location->addItem(tr("This folder:"), QStringLiteral("folder"));
    location->setCurrentIndex(std::max(0, location->findData(settings.newNoteLocation())));
    QLineEdit *newFolder = field(AppSettings::newNoteFolderKey, settings.newNoteFolder(), tr("e.g. Inbox"));
    newFolder->setEnabled(settings.newNoteLocation() == u"folder");
    connect(location, &QComboBox::currentIndexChanged, this, [location, newFolder] {
        AppSettings::instance().setValue(QString::fromLatin1(AppSettings::newNoteLocationKey), location->currentData());
        newFolder->setEnabled(location->currentData().toString() == u"folder");
    });
    placement->addRow(tr("Create new notes in"), location);
    placement->addRow(QString(), newFolder);
    layout->addLayout(placement);
    layout->addWidget(hint(tr("For notes made from the quick switcher and from links to notes that don't exist yet. "
                              "The folder is relative to the open folder.")));

    layout->addWidget(heading(tr("Links")));
    auto *links = new QFormLayout;
    auto *updateLinks = new QComboBox(page);
    updateLinks->addItem(tr("Ask"), QStringLiteral("ask"));
    updateLinks->addItem(tr("Always"), QStringLiteral("always"));
    updateLinks->addItem(tr("Never"), QStringLiteral("never"));
    updateLinks->setCurrentIndex(std::max(0, updateLinks->findData(settings.updateLinks())));
    connect(updateLinks, &QComboBox::currentIndexChanged, this, [updateLinks] {
        AppSettings::instance().setValue(QString::fromLatin1(AppSettings::updateLinksKey), updateLinks->currentData());
    });
    links->addRow(tr("Update links after a rename or move"), updateLinks);
    auto *linkFormat = new QComboBox(page);
    linkFormat->setObjectName(QStringLiteral("linkFormat"));
    linkFormat->addItem(tr("Shortest path when possible"), QStringLiteral("shortest"));
    linkFormat->addItem(tr("Relative path to file"), QStringLiteral("relative"));
    linkFormat->addItem(tr("Absolute path in the open folder"), QStringLiteral("absolute"));
    linkFormat->setCurrentIndex(std::max(0, linkFormat->findData(settings.linkFormat())));
    connect(linkFormat, &QComboBox::currentIndexChanged, this, [linkFormat] {
        AppSettings::instance().setValue(QString::fromLatin1(AppSettings::linkFormatKey), linkFormat->currentData());
    });
    links->addRow(tr("New link format"), linkFormat);
    auto *startup = new QComboBox(page);
    startup->setObjectName(QStringLiteral("startup"));
    startup->addItem(tr("The last session's tabs"), QStringLiteral("session"));
    startup->addItem(tr("A new note"), QStringLiteral("new"));
    startup->addItem(tr("Today's daily note"), QStringLiteral("daily"));
    startup->addItem(tr("A file from the open folder"), QStringLiteral("file"));
    startup->setCurrentIndex(std::max(0, startup->findData(settings.startup())));
    auto *startupFile = new QLineEdit(settings.startupFile(), page);
    startupFile->setObjectName(QStringLiteral("startupFile"));
    startupFile->setPlaceholderText(tr("Path in the open folder, e.g. Home.md"));
    startupFile->setEnabled(settings.startup() == u"file");
    connect(startup, &QComboBox::currentIndexChanged, this, [startup, startupFile] {
        AppSettings::instance().setValue(QString::fromLatin1(AppSettings::startupKey), startup->currentData());
        startupFile->setEnabled(startup->currentData().toString() == u"file");
    });
    connect(startupFile, &QLineEdit::editingFinished, this, [startupFile] {
        AppSettings::instance().setValue(QString::fromLatin1(AppSettings::startupFileKey), startupFile->text().trimmed());
    });
    links->addRow(tr("Open at startup"), startup);
    links->addRow(QString(), startupFile);
    auto *wikiLinks = new QCheckBox(tr("Use [[Wikilinks]] (off: Markdown links)"), page);
    wikiLinks->setObjectName(QStringLiteral("wikiLinks"));
    wikiLinks->setChecked(settings.wikiLinks());
    connect(wikiLinks, &QCheckBox::toggled, this, [](bool on) {
        AppSettings::instance().setValue(QString::fromLatin1(AppSettings::wikiLinksKey), on);
    });
    links->addRow(QString(), wikiLinks);
    layout->addLayout(links);
    layout->addWidget(hint(tr("When a note or folder in the open folder is renamed or moved, the [[links]] and "
                              "Markdown links pointing to it, and the relative links of the notes it holds, can be "
                              "changed to match.")));

    layout->addWidget(heading(tr("Deleted files")));
    auto *deleting = new QFormLayout;
    auto *deleteTo = new QComboBox(page);
    deleteTo->setObjectName(QStringLiteral("deleteTo"));
    deleteTo->addItem(tr("Move to the system trash"), QStringLiteral("system"));
    deleteTo->addItem(tr("Move to the folder's .trash"), QStringLiteral("folder"));
    deleteTo->addItem(tr("Delete permanently"), QStringLiteral("permanent"));
    deleteTo->setCurrentIndex(std::max(0, deleteTo->findData(settings.deleteTo())));
    connect(deleteTo, &QComboBox::currentIndexChanged, this, [deleteTo] {
        AppSettings::instance().setValue(QString::fromLatin1(AppSettings::deleteToKey), deleteTo->currentData());
    });
    deleting->addRow(tr("Deleted files"), deleteTo);
    auto *confirm = new QCheckBox(tr("Ask before deleting"), page);
    confirm->setChecked(settings.confirmDelete());
    connect(confirm, &QCheckBox::toggled, this,
            [](bool on) { AppSettings::instance().setValue(QString::fromLatin1(AppSettings::confirmDeleteKey), on); });
    deleting->addRow(QString(), confirm);
    layout->addLayout(deleting);

    layout->addWidget(heading(tr("Excluded files")));
    auto *excluded = new QPlainTextEdit(settings.excluded().join(u'\n'), page);
    excluded->setPlaceholderText(tr("archive\ndrafts/old\n*.log"));
    excluded->setMaximumHeight(90);
    connect(excluded, &QPlainTextEdit::textChanged, this, [excluded] {
        AppSettings::instance().setValue(QString::fromLatin1(AppSettings::excludedKey), excluded->toPlainText());
    });
    layout->addWidget(excluded);
    layout->addWidget(hint(tr("One folder or pattern per line, relative to the open folder. They are left out of "
                              "search, the graph, the quick switcher, suggestions, tags and backlinks.")));

    layout->addWidget(heading(tr("Version history")));
    auto *history = new QFormLayout;
    auto *keep = new QCheckBox(tr("Keep copies of notes as they are opened and saved"), page);
    keep->setChecked(settings.snapshots());
    connect(keep, &QCheckBox::toggled, this,
            [](bool on) { AppSettings::instance().setValue(QString::fromLatin1(AppSettings::snapshotsKey), on); });
    history->addRow(QString(), keep);
    auto *minutes = new QSpinBox(page);
    minutes->setRange(0, 240);
    minutes->setSuffix(tr(" min"));
    minutes->setValue(settings.snapshotMinutes());
    connect(minutes, &QSpinBox::valueChanged, this,
            [](int value) { AppSettings::instance().setValue(QString::fromLatin1(AppSettings::snapshotMinutesKey), value); });
    history->addRow(tr("At most one copy every"), minutes);
    auto *days = new QSpinBox(page);
    days->setRange(1, 365);
    days->setSuffix(tr(" days"));
    days->setValue(settings.snapshotDays());
    connect(days, &QSpinBox::valueChanged, this,
            [](int value) { AppSettings::instance().setValue(QString::fromLatin1(AppSettings::snapshotDaysKey), value); });
    history->addRow(tr("Keep them for"), days);
    layout->addLayout(history);
    layout->addWidget(hint(tr("File → Version History shows a note's copies and can bring one back. They're kept in "
                              "MDEditor's own data folder, not next to the notes.")));

    layout->addWidget(heading(tr("Templates")));
    auto *templates = new QFormLayout;
    templates->addRow(tr("Templates folder"),
                      field(AppSettings::templatesFolderKey, settings.templatesFolder(), QStringLiteral("templates")));
    layout->addLayout(templates);
    layout->addWidget(hint(tr("Format → Insert → Template… inserts a note from this folder at the cursor. "
                              "{{title}}, {{date}} and {{time}} are filled in, also with a format: "
                              "{{date:dddd, D MMMM YYYY}}. Folders are relative to the open folder.")));
    layout->addStretch();
    return page;
}

QWidget *SettingsDialog::createUpdatesPage()
{
    auto *page = new QWidget;
    auto *layout = new QVBoxLayout(page);
    layout->addWidget(heading(tr("Updates")));
    layout->addWidget(new QLabel(tr("This is MDEditor %1.").arg(QApplication::applicationVersion()), page));

    auto *onStart = new QCheckBox(tr("Check for updates when MDEditor starts"), page);
    onStart->setChecked(AppSettings::instance().checkUpdatesOnStart());
    connect(onStart, &QCheckBox::toggled, this,
            [](bool checked) { AppSettings::instance().setValue(AppSettings::checkUpdatesOnStartKey, checked); });
    layout->addWidget(onStart);

    auto *now = new QPushButton(tr("Check Now"), page);
    connect(now, &QPushButton::clicked, this, &SettingsDialog::checkForUpdatesRequested);
    auto *row = new QHBoxLayout;
    row->addWidget(now);
    row->addStretch();
    layout->addLayout(row);
    layout->addWidget(hint(tr("A check asks GitHub (api.github.com) for the latest MDEditor release; nothing about "
                              "you or your files is sent. At startup it runs at most once a day and only speaks up "
                              "when there's a new version. The Windows setup and the AppImage can install the "
                              "update themselves; the .deb and .zip link to the download.")));
    layout->addStretch();
    return page;
}

QWidget *SettingsDialog::createPluginsPage()
{
    auto *page = new QWidget;
    auto *layout = new QVBoxLayout(page);
    layout->addWidget(heading(tr("Plugins")));
    layout->addWidget(hint(tr("Plugins are JavaScript files that run inside MDEditor. Only enable plugins you "
                              "trust. Plugins can't access files or the network, only the open document.")));

    auto *list = new QListWidget(page);
    auto *details = new QPlainTextEdit(page);
    details->setReadOnly(true);
    details->setMaximumBlockCount(400);

    auto showDetails = [list, details] {
        details->clear();
        const QListWidgetItem *item = list->currentItem();
        if (!item)
            return;
        for (const PluginManager::Info &info : PluginManager::instance().plugins()) {
            if (info.id != item->data(Qt::UserRole).toString())
                continue;
            QStringList lines;
            lines << QStringLiteral("%1 %2").arg(info.name, info.version);
            if (!info.author.isEmpty())
                lines << tr("Author: %1").arg(info.author);
            if (!info.description.isEmpty())
                lines << info.description;
            lines << tr("Folder: %1").arg(QDir::toNativeSeparators(info.directory));
            lines << (info.loaded ? tr("Status: loaded") : info.enabled ? tr("Status: failed") : tr("Status: disabled"));
            if (!info.error.isEmpty())
                lines << tr("Error: %1").arg(info.error);
            if (!info.log.isEmpty())
                lines << QString() << tr("Log:") << info.log;
            details->setPlainText(lines.join(u'\n'));
        }
    };

    auto populate = [list, showDetails] {
        const QString current = list->currentItem() ? list->currentItem()->data(Qt::UserRole).toString() : QString();
        const QSignalBlocker blocker(list);
        list->clear();
        for (const PluginManager::Info &info : PluginManager::instance().plugins()) {
            QString label = info.version.isEmpty() ? info.name : QStringLiteral("%1  %2").arg(info.name, info.version);
            if (!info.error.isEmpty())
                label += tr("  (error)");
            auto *item = new QListWidgetItem(label, list);
            item->setData(Qt::UserRole, info.id);
            item->setFlags(item->flags() | Qt::ItemIsUserCheckable);
            item->setCheckState(info.enabled ? Qt::Checked : Qt::Unchecked);
            if (info.id == current)
                list->setCurrentItem(item);
        }
        if (!list->currentItem() && list->count() > 0)
            list->setCurrentRow(0);
        showDetails();
    };
    populate();
    connect(&PluginManager::instance(), &PluginManager::pluginsChanged, list, populate);
    connect(list, &QListWidget::currentItemChanged, list, showDetails);
    connect(list, &QListWidget::itemChanged, this, [](QListWidgetItem *item) {
        // Deferred: re-loading rebuilds this list, which must not happen inside its own signal.
        const QString id = item->data(Qt::UserRole).toString();
        const bool enabled = item->checkState() == Qt::Checked;
        QMetaObject::invokeMethod(&PluginManager::instance(),
                                  [id, enabled] { PluginManager::instance().setEnabled(id, enabled); },
                                  Qt::QueuedConnection);
    });

    auto *create = new QPushButton(tr("Create plugin…"), page);
    connect(create, &QPushButton::clicked, this, [this] {
        const QString name = QInputDialog::getText(this, tr("Create Plugin"), tr("Plugin name:"));
        if (name.trimmed().isEmpty())
            return;
        QString error;
        const QString directory = PluginManager::instance().createPlugin(name, &error);
        if (directory.isEmpty()) {
            QMessageBox::warning(this, tr("Create Plugin"), error);
            return;
        }
        QDesktopServices::openUrl(QUrl::fromLocalFile(directory));
    });
    auto *openFolder = new QPushButton(tr("Open plugins folder"), page);
    connect(openFolder, &QPushButton::clicked, this, [] {
        const QString directory = PluginManager::instance().pluginsDirectory();
        QDir().mkpath(directory);
        QDesktopServices::openUrl(QUrl::fromLocalFile(directory));
    });
    auto *reload = new QPushButton(tr("Reload"), page);
    connect(reload, &QPushButton::clicked, this, [] { PluginManager::instance().reload(); });

    auto *buttons = new QHBoxLayout;
    buttons->addWidget(create);
    buttons->addWidget(openFolder);
    buttons->addWidget(reload);
    buttons->addStretch();

    layout->addWidget(list, 1);
    layout->addWidget(details, 1);
    layout->addLayout(buttons);
    return page;
}

QWidget *SettingsDialog::createAppearancePage()
{
    auto *page = new QWidget;
    auto *layout = new QVBoxLayout(page);
    layout->addWidget(heading(tr("Appearance")));

    // Interface language: read once at start-up, so it applies after a restart.
    auto *languageRow = new QHBoxLayout;
    auto *language = new QComboBox(page);
    language->setObjectName(QStringLiteral("language"));
    language->addItem(tr("System language"), QString());
    for (const QString &code : Translation::available())
        language->addItem(Translation::nativeName(code), code);
    const QString chosen = AppSettings::instance().value(QLatin1String(AppSettings::languageKey)).toString();
    language->setCurrentIndex(std::max(0, language->findData(chosen)));
    auto *restart = hint(tr("Restart MDEditor to change the language."));
    restart->setVisible(false);
    connect(language, &QComboBox::currentIndexChanged, this, [language, restart] {
        const QString code = language->currentData().toString();
        AppSettings::instance().setValue(QLatin1String(AppSettings::languageKey), code); // empty: the system's
        restart->setVisible(true);
    });
    languageRow->addWidget(new QLabel(tr("Language")));
    languageRow->addWidget(language);
    languageRow->addStretch();
    layout->addLayout(languageRow);
    layout->addWidget(restart);

    // Theme list.
    auto *themes = new QListWidget(page);
    themes->setIconSize(QSize(48, 16));
    auto populate = [this, themes] {
        const QSignalBlocker blocker(themes);
        themes->clear();
        for (const Theme &theme : ThemeManager::instance().themes()) {
            auto *item = new QListWidgetItem(swatch(theme, palette()), theme.name, themes);
            item->setData(Qt::UserRole, theme.id);
            if (theme.id == AppSettings::instance().theme())
                themes->setCurrentItem(item);
        }
    };
    populate();
    connect(&ThemeManager::instance(), &ThemeManager::themesChanged, themes, populate);
    connect(themes, &QListWidget::currentItemChanged, this, [](QListWidgetItem *item) {
        if (item)
            AppSettings::instance().setValue(AppSettings::themeKey, item->data(Qt::UserRole).toString());
    });

    auto *openThemes = new QPushButton(tr("Open themes folder"), page);
    connect(openThemes, &QPushButton::clicked, this, [] {
        const QString directory = ThemeManager::instance().userThemesDirectory();
        QDir().mkpath(directory);
        QDesktopServices::openUrl(QUrl::fromLocalFile(directory));
    });
    auto *reloadThemes = new QPushButton(tr("Reload themes"), page);
    connect(reloadThemes, &QPushButton::clicked, this, [] { ThemeManager::instance().reloadUserThemes(); });
    auto *themeButtons = new QHBoxLayout;
    themeButtons->addWidget(openThemes);
    themeButtons->addWidget(reloadThemes);
    themeButtons->addStretch();

    layout->addWidget(new QLabel(tr("Theme")));
    layout->addWidget(themes, 1);
    layout->addLayout(themeButtons);
    layout->addWidget(hint(tr("Add your own themes as JSON files in the themes folder (see docs/themes.md).")));

    // Fonts: the editor's text, the interface, code. Each is a family or the system's.
    auto *form = new QFormLayout;
    const auto familyRow = [this, page](const char *key, QFontComboBox::FontFilters filters, const QString &name) {
        auto *family = new QFontComboBox(page);
        family->setFontFilters(filters);
        family->setObjectName(name);
        auto *useDefault = new QCheckBox(tr("System default"), page);
        const QString current = AppSettings::instance().value(QLatin1String(key)).toString();
        useDefault->setChecked(current.isEmpty());
        family->setEnabled(!current.isEmpty());
        if (!current.isEmpty())
            family->setCurrentFont(QFont(current));
        connect(useDefault, &QCheckBox::toggled, this, [family, key](bool checked) {
            family->setEnabled(!checked);
            AppSettings::instance().setValue(QLatin1String(key), checked ? QString() : family->currentFont().family());
        });
        connect(family, &QFontComboBox::currentFontChanged, this, [useDefault, key](const QFont &font) {
            if (!useDefault->isChecked())
                AppSettings::instance().setValue(QLatin1String(key), font.family());
        });
        auto *row = new QHBoxLayout;
        row->addWidget(family, 1);
        row->addWidget(useDefault);
        return row;
    };

    auto *size = new QDoubleSpinBox(page);
    size->setRange(8, 32);
    size->setSingleStep(0.5);
    size->setDecimals(1);
    size->setSuffix(tr(" pt"));
    size->setValue(AppSettings::instance().fontSize());
    connect(size, &QDoubleSpinBox::valueChanged, this,
            [](double value) { AppSettings::instance().setValue(AppSettings::fontSizeKey, value); });

    form->addRow(tr("Editor font"), familyRow(AppSettings::fontFamilyKey, QFontComboBox::AllFonts, QStringLiteral("editorFont")));
    form->addRow(tr("Font size"), size);
    form->addRow(tr("Interface font"),
                 familyRow(AppSettings::interfaceFontFamilyKey, QFontComboBox::AllFonts, QStringLiteral("interfaceFont")));
    form->addRow(tr("Monospace font"),
                 familyRow(AppSettings::monoFontFamilyKey, QFontComboBox::MonospacedFonts, QStringLiteral("monospaceFont")));
    // Accent color: links, selection, checkboxes; the theme's unless one is chosen.
    auto *accentRow = new QHBoxLayout;
    auto *accent = new QPushButton(page);
    accent->setObjectName(QStringLiteral("accent"));
    auto *themeAccent = new QPushButton(tr("Theme's"), page);
    const auto showAccent = [accent, themeAccent] {
        const QColor color = AppSettings::instance().accent();
        QPixmap swatch(28, 14);
        swatch.fill(color.isValid() ? color : ThemeManager::instance().current().accent);
        accent->setIcon(QIcon(swatch));
        accent->setText(color.isValid() ? color.name() : tr("From the theme"));
        themeAccent->setEnabled(color.isValid());
    };
    showAccent();
    connect(accent, &QPushButton::clicked, this, [this, showAccent] {
        const QColor current = AppSettings::instance().accent();
        const QColor chosen = QColorDialog::getColor(current.isValid() ? current : ThemeManager::instance().current().accent, this,
                                                     tr("Accent Color"));
        if (!chosen.isValid())
            return;
        AppSettings::instance().setValue(QString::fromLatin1(AppSettings::accentKey), chosen.name());
        showAccent();
    });
    connect(themeAccent, &QPushButton::clicked, this, [showAccent] {
        AppSettings::instance().setValue(QString::fromLatin1(AppSettings::accentKey), QString());
        showAccent();
    });
    accentRow->addWidget(accent, 1);
    accentRow->addWidget(themeAccent);
    form->addRow(tr("Accent color"), accentRow);
    layout->addLayout(form);
    return page;
}

QWidget *SettingsDialog::createEditorPage()
{
    auto *page = new QWidget;
    auto *layout = new QVBoxLayout(page);
    layout->addWidget(heading(tr("Editor")));

    auto *form = new QFormLayout;
    auto *width = new QSpinBox(page);
    width->setRange(0, 300);
    width->setSuffix(tr(" characters"));
    width->setSpecialValueText(tr("Full width"));
    width->setValue(AppSettings::instance().readableWidth());
    connect(width, &QSpinBox::valueChanged, this,
            [](int value) { AppSettings::instance().setValue(AppSettings::readableWidthKey, value); });
    form->addRow(tr("Readable line length"), width);

    auto *indent = new QSpinBox(page);
    indent->setRange(1, 8);
    indent->setSuffix(tr(" spaces wide"));
    indent->setValue(AppSettings::instance().indentSize());
    connect(indent, &QSpinBox::valueChanged, this,
            [](int value) { AppSettings::instance().setValue(AppSettings::indentSizeKey, value); });
    auto *tabs = new QCheckBox(tr("Indent with tabs"), page);
    tabs->setChecked(AppSettings::instance().indentWithTabs());
    connect(tabs, &QCheckBox::toggled, this,
            [](bool on) { AppSettings::instance().setValue(QString::fromLatin1(AppSettings::indentWithTabsKey), on); });
    auto *indentRow = new QHBoxLayout;
    indentRow->addWidget(indent);
    indentRow->addWidget(tabs);
    indentRow->addStretch();
    form->addRow(tr("Indentation"), indentRow);

    auto *attachments = new QLineEdit(AppSettings::instance().attachmentsFolder(), page);
    connect(attachments, &QLineEdit::editingFinished, this, [attachments] {
        const QString folder = attachments->text().trimmed();
        AppSettings::instance().setValue(AppSettings::attachmentsFolderKey,
                                         folder.isEmpty() ? QStringLiteral("assets") : folder);
    });
    form->addRow(tr("Pasted images folder"), attachments);
    auto *attachmentPlace = new QComboBox(page);
    attachmentPlace->addItem(tr("In that folder next to the note"), QStringLiteral("subfolder"));
    attachmentPlace->addItem(tr("Next to the note"), QStringLiteral("same"));
    attachmentPlace->addItem(tr("In that folder in the open folder"), QStringLiteral("root"));
    attachmentPlace->setCurrentIndex(std::max(0, attachmentPlace->findData(AppSettings::instance().attachmentLocation())));
    connect(attachmentPlace, &QComboBox::currentIndexChanged, this, [attachmentPlace] {
        AppSettings::instance().setValue(QString::fromLatin1(AppSettings::attachmentLocationKey), attachmentPlace->currentData());
    });
    form->addRow(tr("Save pasted images"), attachmentPlace);

    auto *encoding = new QComboBox(page);
    for (const QString &name : Encodings::common()) {
        if (!name.startsWith(u"UTF"))
            encoding->addItem(Encodings::label(name, false), name);
    }
    encoding->setCurrentIndex(encoding->findData(AppSettings::instance().fallbackEncoding()));
    connect(encoding, &QComboBox::currentIndexChanged, this, [encoding] {
        AppSettings::instance().setValue(AppSettings::fallbackEncodingKey, encoding->currentData());
    });
    form->addRow(tr("Encoding of other files"), encoding);

    const auto toggle = [&](const QString &text, const char *key, bool on) {
        auto *box = new QCheckBox(text, page);
        box->setChecked(on);
        const QString name = QString::fromLatin1(key);
        connect(box, &QCheckBox::toggled, this, [name](bool checked) { AppSettings::instance().setValue(name, checked); });
        return box;
    };
    form->addRow(QString(), toggle(tr("Show images from the web (they are downloaded when shown)"),
                                   AppSettings::remoteImagesKey, AppSettings::instance().remoteImages()));
    form->addRow(QString(), toggle(tr("Show the note's name as a title above it (edit it to rename the file)"),
                                   AppSettings::inlineTitleKey, AppSettings::instance().inlineTitle()));
    form->addRow(QString(), toggle(tr("Show line numbers"), AppSettings::lineNumbersKey, AppSettings::instance().lineNumbers()));
    form->addRow(QString(), toggle(tr("Show indentation guides in lists"), AppSettings::indentGuidesKey,
                                   AppSettings::instance().indentGuides()));
    auto *properties = new QComboBox(page);
    properties->setObjectName(QStringLiteral("propertiesInDocument"));
    properties->addItem(tr("Visible"), QStringLiteral("visible"));
    properties->addItem(tr("Hidden"), QStringLiteral("hidden"));
    properties->addItem(tr("Source"), QStringLiteral("source"));
    properties->setCurrentIndex(std::max(0, properties->findData(AppSettings::instance().propertiesInDocument())));
    connect(properties, &QComboBox::currentIndexChanged, this, [properties] {
        AppSettings::instance().setValue(QString::fromLatin1(AppSettings::propertiesInDocumentKey), properties->currentData());
    });
    form->addRow(tr("Properties in notes"), properties);
    form->addRow(QString(), toggle(tr("Strict line breaks: a single line break doesn't break the line in the reading "
                                      "view, exports and previews (Markdown's rule)"),
                                   AppSettings::strictLineBreaksKey, AppSettings::instance().strictLineBreaks()));
    form->addRow(QString(), toggle(tr("Close brackets and quotes as they are typed"), AppSettings::autoPairBracketsKey,
                                   AppSettings::instance().autoPairBrackets()));
    form->addRow(QString(), toggle(tr("Close `code` and wrap a selection in **, ==, ~, $ as they are typed"),
                                   AppSettings::autoPairMarkdownKey, AppSettings::instance().autoPairMarkdown()));
    form->addRow(QString(), toggle(tr("Turn formatted text pasted from web pages and documents into Markdown "
                                      "(Ctrl+Shift+V pastes plain text)"),
                                   AppSettings::convertPastedHtmlKey, AppSettings::instance().convertPastedHtml()));
    form->addRow(QString(), toggle(tr("Slash commands: “/” at the start of a line or after a space lists the commands"),
                                   AppSettings::slashCommandsKey, AppSettings::instance().slashCommands()));

    layout->addLayout(form);
    layout->addWidget(hint(tr("Pasted images are saved in this folder, next to the note.")));
    layout->addWidget(hint(tr("Files are read as UTF-8 when they are valid UTF-8 or start with a byte order mark, "
                              "and in the encoding above otherwise. They are saved in the encoding they were read "
                              "in; the status bar shows it and can change it.")));

    layout->addWidget(heading(tr("Spelling")));
    auto *languages = new QListWidget(page);
    const QStringList enabled = SpellChecker::configuredLanguages();
    for (const SpellChecker::Dictionary &dictionary : SpellChecker::available()) {
        auto *item = new QListWidgetItem(QStringLiteral("%1  (%2)").arg(dictionary.name(), dictionary.code), languages);
        item->setData(Qt::UserRole, dictionary.code);
        item->setFlags(item->flags() | Qt::ItemIsUserCheckable);
        item->setCheckState(enabled.contains(dictionary.code) ? Qt::Checked : Qt::Unchecked);
    }
    languages->setMaximumHeight(160);
    connect(languages, &QListWidget::itemChanged, this, [languages] {
        QStringList codes;
        for (int i = 0; i < languages->count(); ++i) {
            if (languages->item(i)->checkState() == Qt::Checked)
                codes << languages->item(i)->data(Qt::UserRole).toString();
        }
        AppSettings::instance().setValue(AppSettings::spellLanguagesKey, codes.join(u',')); // empty: no checking
    });
    layout->addWidget(languages);
    auto *dictionaries = new QPushButton(tr("Open dictionaries folder"), page);
    connect(dictionaries, &QPushButton::clicked, this, [] {
        QDir().mkpath(SpellChecker::userFolder());
        QDesktopServices::openUrl(QUrl::fromLocalFile(SpellChecker::userFolder()));
    });
    auto *row = new QHBoxLayout;
    row->addWidget(dictionaries);
    row->addStretch();
    layout->addLayout(row);
    layout->addWidget(hint(tr("Words are checked in every language ticked. More Hunspell dictionaries (.aff and .dic "
                              "files, e.g. from LibreOffice) can be put in the dictionaries folder; the words you "
                              "add are kept there in words.dic.")));
    layout->addStretch();
    return page;
}

QWidget *SettingsDialog::createFormattingPage()
{
    auto *page = new QWidget;
    auto *layout = new QVBoxLayout(page);
    layout->addWidget(heading(tr("Formatting")));
    layout->addWidget(hint(tr("Prettify (Shift+Alt+F) works on the selection, the code block or table under the "
                              "cursor; Prettify Document handles every code block and table. Indentation comes "
                              "from the Editor page.")));

    auto *onSave = new QCheckBox(tr("Prettify the document when saving"), page);
    onSave->setChecked(AppSettings::instance().formatOnSave());
    connect(onSave, &QCheckBox::toggled, this,
            [](bool checked) { AppSettings::instance().setValue(AppSettings::formatOnSaveKey, checked); });
    layout->addWidget(onSave);

    layout->addWidget(new QLabel(tr("External formatters")));
    auto *form = new QFormLayout;
    const FormatterRegistry &registry = FormatterRegistry::instance();
    for (const QString &language : registry.builtinLanguages()) {
        auto *command = new QLineEdit(AppSettings::instance().formatterCommand(language), page);
        const QString detected = registry.detectedCommand(language);
        command->setPlaceholderText(detected.isEmpty() ? tr("built-in") : tr("auto: %1").arg(detected));
        connect(command, &QLineEdit::editingFinished, this, [command, language] {
            AppSettings::instance().setFormatterCommand(language, command->text().trimmed());
        });
        form->addRow(language, command);
    }
    layout->addLayout(form);
    layout->addWidget(hint(tr("Leave a field empty to use an installed tool (clang-format, ruff, black, prettier, "
                              "gofmt) or the built-in formatter. Type \"builtin\" to always use the built-in one, "
                              "or any command that reads code on stdin and writes the result to stdout.")));
    layout->addStretch();
    return page;
}
