#include "TestHarness.h"
#include "app/AppSettings.h"
#include "app/Bookmarks.h"
#include "app/EditorTab.h"
#include "app/MainWindow.h"
#include "notes/NoteIndex.h"
#include "panels/BookmarksPanel.h"
#include "panels/FileSidebar.h"
#include "panels/FolderPanel.h"

#include <QApplication>
#include <QDir>
#include <QElapsedTimer>
#include <QFile>
#include <QListWidget>
#include <QPushButton>
#include <QSettings>
#include <QTemporaryDir>
#include <QToolButton>

namespace {

template <typename Condition>
bool waitUntil(Condition condition, int milliseconds = 5000)
{
    QElapsedTimer timer;
    timer.start();
    while (!condition() && timer.elapsed() < milliseconds)
        QApplication::processEvents(QEventLoop::AllEvents, 10);
    return condition();
}

struct Sections {
    FileSidebar sidebar;
    QToolButton *favorites = nullptr;
    QToolButton *vault = nullptr;
    QToolButton *files = nullptr;

    Sections()
    {
        sidebar.setAttribute(Qt::WA_DontShowOnScreen);
        sidebar.resize(300, 700);
        sidebar.show();
        QApplication::processEvents();
        favorites = sidebar.findChild<QToolButton *>(QStringLiteral("favoritesSectionHeader"));
        vault = sidebar.findChild<QToolButton *>(QStringLiteral("vaultSectionHeader"));
        files = sidebar.findChild<QToolButton *>(QStringLiteral("filesSectionHeader"));
    }
    int top(QToolButton *header)
    {
        QApplication::processEvents();
        return header->mapTo(&sidebar, QPoint(0, 0)).y();
    }
};

void writeFile(const QString &path, const QByteArray &text)
{
    QDir().mkpath(QFileInfo(path).absolutePath());
    QFile file(path);
    CHECK(file.open(QIODevice::WriteOnly));
    file.write(text);
}

} // namespace

TEST_CASE(sidebar_vault_section_invites_to_open_one)
{
    FileSidebar sidebar;
    sidebar.show();
    int requests = 0;
    QObject::connect(&sidebar, &FileSidebar::openVaultRequested, &sidebar, [&] { ++requests; });
    auto *open = sidebar.findChild<QPushButton *>(QStringLiteral("openVault"));
    CHECK(open != nullptr);
    if (!open)
        return;
    CHECK(open->isVisibleTo(&sidebar) && !sidebar.vault()->isVisibleTo(&sidebar));
    open->click();
    CHECK(requests == 1);
    QTemporaryDir dir;
    sidebar.setVaultRoot(dir.path());
    CHECK(sidebar.vault()->isVisibleTo(&sidebar) && !open->isVisibleTo(&sidebar));
    CHECK(sidebar.vaultRoot() == QDir(dir.path()).absolutePath());
    sidebar.setVaultRoot(QString());
    CHECK(open->isVisibleTo(&sidebar) && sidebar.vaultRoot().isEmpty());
}

// The last section must not jump to the bottom of the window when it folds.
TEST_CASE(sidebar_folding_a_section_leaves_its_header_where_it_was)
{
    Sections s;
    CHECK(s.favorites && s.vault && s.files);
    if (!s.files)
        return;
    const int favorites = s.top(s.favorites), vault = s.top(s.vault), files = s.top(s.files);
    s.files->click();
    CHECK(s.top(s.files) == files && s.top(s.vault) == vault && s.top(s.favorites) == favorites);
    s.files->click();
    CHECK(s.top(s.files) == files);
    CHECK(s.sidebar.files()->height() > 50);
}

TEST_CASE(sidebar_folding_a_section_gives_its_space_to_the_one_below)
{
    Sections s;
    if (!s.files)
        return;
    const int vault = s.top(s.vault), filesTop = s.top(s.files);
    const int filesHeight = s.sidebar.files()->height();
    s.vault->click();
    CHECK(s.top(s.vault) == vault && s.top(s.files) < filesTop);
    CHECK(s.sidebar.files()->height() > filesHeight);
    // All folded: the headers stack at the top.
    s.favorites->click();
    s.files->click();
    CHECK(s.top(s.favorites) < s.top(s.vault) && s.top(s.vault) < s.top(s.files) && s.top(s.files) < 150);
    s.vault->click();
    CHECK(s.top(s.files) > 150);
    // Unfolding lifts the height limit of a folded section.
    QWidget *section = s.sidebar.findChild<QWidget *>(QStringLiteral("favoritesSection"));
    CHECK(section && section->maximumHeight() < 100);
    s.favorites->click();
    CHECK(section && section->maximumHeight() == QWIDGETSIZE_MAX);
}

TEST_CASE(sidebar_remembers_which_sections_are_open)
{
    {
        FileSidebar sidebar;
        sidebar.restoreLayout();
        sidebar.setOpen(FileSidebar::Section::Favorites, false);
        sidebar.saveLayout();
    }
    {
        FileSidebar sidebar;
        sidebar.restoreLayout();
        CHECK(!sidebar.isOpen(FileSidebar::Section::Favorites) && sidebar.isOpen(FileSidebar::Section::Files));
        CHECK(!sidebar.favorites()->isVisibleTo(&sidebar));
        sidebar.setOpen(FileSidebar::Section::Favorites, true);
        sidebar.saveLayout();
    }
}

TEST_CASE(vault_drives_the_index_while_files_browse_elsewhere)
{
    QTemporaryDir dir;
    const QString vault = QDir::cleanPath(dir.filePath(QStringLiteral("vault")));
    const QString other = QDir::cleanPath(dir.filePath(QStringLiteral("other")));
    writeFile(vault + QStringLiteral("/Note.md"), "[[Linked]]\n");
    writeFile(vault + QStringLiteral("/Linked.md"), "x\n");
    writeFile(other + QStringLiteral("/Loose.md"), "y\n");
    QSettings().remove(QStringLiteral("session"));
    QSettings().remove(QStringLiteral("window"));
    QSettings().remove(QStringLiteral("bookmarks"));
    AppSettings::instance().setValue(QStringLiteral("vault/path"), vault);
    {
        MainWindow window;
        window.show();
        auto *index = window.findChild<NoteIndex *>();
        auto *sidebar = window.findChild<FileSidebar *>();
        CHECK(index && sidebar);
        if (!index || !sidebar)
            return;
        CHECK(index->root() == vault && sidebar->vaultRoot() == vault);
        window.openFolder(other);
        CHECK(sidebar->files()->rootPath() == other);
        CHECK(index->root() == vault); // the vault stays the index
        CHECK(waitUntil([&] { return !index->scanning() && index->notes().size() == 2; }));
        // A favorite folder opens in Files.
        Bookmarks::add(vault);
        auto *favorites = sidebar->favorites()->list();
        CHECK(favorites->count() == 1);
        emit favorites->itemClicked(favorites->item(0));
        CHECK(sidebar->files()->rootPath() == vault);
        // Without a vault the index follows Files.
        window.openFolder(other);
        QAction *close = nullptr;
        for (QAction *a : window.findChildren<QAction *>()) {
            if (a->text() == QStringLiteral("Close Vault"))
                close = a;
        }
        CHECK(close != nullptr);
        if (close)
            close->trigger();
        CHECK(sidebar->vaultRoot().isEmpty() && index->root() == other);
        CHECK(AppSettings::instance().value(QStringLiteral("vault/path")).toString().isEmpty());
    }
    QSettings().remove(QStringLiteral("vault/path"));
    QSettings().remove(QStringLiteral("bookmarks"));
}
