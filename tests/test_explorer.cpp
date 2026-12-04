#include "TestHarness.h"
#include "app/AppSettings.h"
#include "app/EditorTab.h"
#include "app/MainWindow.h"
#include "app/RecentFiles.h"
#include "editor/MarkdownEditor.h"
#include "notes/NoteIndex.h"
#include "panels/BookmarksPanel.h"
#include "panels/FolderPanel.h"
#include "panels/SearchPanel.h"

#include <QAbstractItemModel>
#include <QApplication>
#include <QClipboard>
#include <QImage>
#include <QDir>
#include <QElapsedTimer>
#include <QFile>
#include <QFileSystemModel>
#include <QKeyEvent>
#include <QSettings>
#include <QTemporaryDir>
#include <QTreeView>
#include <QTreeWidget>

namespace {

void writeNote(const QString &path, const QByteArray &text, int ageSeconds = 0)
{
    QDir().mkpath(QFileInfo(path).absolutePath());
    QFile file(path);
    CHECK(file.open(QIODevice::WriteOnly));
    file.write(text);
    file.close();
    if (ageSeconds) {
        CHECK(file.open(QIODevice::ReadWrite));
        file.setFileTime(QDateTime::currentDateTime().addSecs(-ageSeconds), QFileDevice::FileModificationTime);
    }
}

bool waitFor(const std::function<bool()> &done, int ms = 5000)
{
    QElapsedTimer timer;
    timer.start();
    while (!done() && timer.elapsed() < ms)
        QCoreApplication::processEvents(QEventLoop::AllEvents, 20);
    return done();
}

QString readText(const QString &path)
{
    QFile file(path);
    return file.open(QIODevice::ReadOnly) ? QString::fromUtf8(file.readAll()) : QString();
}

QStringList shownNames(FolderPanel &panel)
{
    QTreeView *tree = panel.tree();
    QStringList names;
    const QModelIndex root = tree->rootIndex();
    for (int row = 0; row < tree->model()->rowCount(root); ++row)
        names << tree->model()->index(row, 0, root).data().toString();
    return names;
}

} // namespace

TEST_CASE(explorer_sorts_and_selects_several)
{
    QTemporaryDir dir;
    writeNote(dir.filePath(QStringLiteral("a.md")), "a", 3600);
    writeNote(dir.filePath(QStringLiteral("b.md")), "b", 60);
    writeNote(dir.filePath(QStringLiteral("c.md")), "c", 7200);
    writeNote(dir.filePath(QStringLiteral("sub/x.md")), "x");
    FolderPanel panel;
    panel.setRootPath(dir.path());
    CHECK(waitFor([&panel] { return shownNames(panel).size() == 4; }));
    panel.setSort(FolderPanel::Sort::NameAscending);
    CHECK(waitFor([&panel] { return shownNames(panel) == QStringList{"sub", "a", "b", "c"}; }));
    panel.setSort(FolderPanel::Sort::ModifiedNewest);
    CHECK(waitFor([&panel] { return shownNames(panel).mid(1) == QStringList{"b", "a", "c"}; }));
    writeNote(dir.filePath(QStringLiteral("n10.md")), "", 9000);
    writeNote(dir.filePath(QStringLiteral("n2.md")), "", 9000);
    panel.setSort(FolderPanel::Sort::NameAscending);
    CHECK(waitFor([&panel] { return shownNames(panel) == QStringList{"sub", "a", "b", "c", "n2", "n10"}; })); // natural order
    QFile::remove(dir.filePath(QStringLiteral("n10.md")));
    QFile::remove(dir.filePath(QStringLiteral("n2.md")));
    CHECK(waitFor([&panel] { return shownNames(panel).size() == 4; }));
    panel.setSort(FolderPanel::Sort::NameDescending);
    CHECK(waitFor([&panel] { return shownNames(panel) == QStringList{"sub", "c", "b", "a"}; })); // folders stay first
    CHECK(QSettings().value(QStringLiteral("explorer/sort")).toInt() == int(FolderPanel::Sort::NameDescending));
    // By creation time (the modification time where the file system has none): folders still first.
    panel.setSort(FolderPanel::Sort::CreatedNewest);
    CHECK(waitFor([&panel] { return shownNames(panel).size() == 4 && shownNames(panel).first() == u"sub"; }));
    CHECK(QSettings().value(QStringLiteral("explorer/sort")).toInt() == int(FolderPanel::Sort::CreatedNewest));
    panel.setSort(FolderPanel::Sort::NameAscending);

    // Ctrl+click selections; Delete asks about all of them at once.
    QTreeView *tree = panel.tree();
    for (int row = 0; row < tree->model()->rowCount(tree->rootIndex()); ++row) {
        const QModelIndex index = tree->model()->index(row, 0, tree->rootIndex());
        if (index.data().toString() == u"a" || index.data().toString() == u"c")
            tree->selectionModel()->select(index, QItemSelectionModel::Select | QItemSelectionModel::Rows);
    }
    CHECK(panel.selectedPaths().size() == 2);
    QStringList deleting;
    QObject::connect(&panel, &FolderPanel::deleteManyRequested, [&deleting](const QStringList &paths) { deleting = paths; });
    QKeyEvent del(QEvent::KeyPress, Qt::Key_Delete, Qt::NoModifier);
    QApplication::sendEvent(tree, &del);
    CHECK(deleting.size() == 2);
}

TEST_CASE(moving_several_notes_asks_once_and_updates_links)
{
    QSettings().remove(QStringLiteral("session"));
    QSettings().remove(QStringLiteral("window"));
    AppSettings::instance().setValue(QString::fromLatin1(AppSettings::updateLinksKey), QStringLiteral("always"));
    QTemporaryDir dir;
    writeNote(dir.filePath(QStringLiteral("Home.md")), "[a](A.md) [b](B.md) [[A]]\n");
    writeNote(dir.filePath(QStringLiteral("A.md")), "[home](Home.md)\n");
    writeNote(dir.filePath(QStringLiteral("B.md")), "b\n");
    QDir().mkpath(dir.filePath(QStringLiteral("archive")));
    {
        MainWindow window;
        window.show();
        CHECK(window.openFile(dir.filePath(QStringLiteral("Home.md"))));
        auto *index = window.findChild<NoteIndex *>();
        CHECK(waitFor([index] { return !index->scanning() && index->notes().size() == 3; }));
        auto *panel = window.findChild<FolderPanel *>(QStringLiteral("filesPanel"));
        emit panel->moveManyRequested({dir.filePath(QStringLiteral("A.md")), dir.filePath(QStringLiteral("B.md"))},
                                      dir.filePath(QStringLiteral("archive")));
        CHECK(QFile::exists(dir.filePath(QStringLiteral("archive/A.md"))) && QFile::exists(dir.filePath(QStringLiteral("archive/B.md"))));
        CHECK(readText(dir.filePath(QStringLiteral("Home.md"))) == "[a](archive/A.md) [b](archive/B.md) [[A]]\n");
        CHECK(readText(dir.filePath(QStringLiteral("archive/A.md"))) == "[home](../Home.md)\n");

        // Search in a folder: only its files.
        auto *search = window.findChild<SearchPanel *>();
        CHECK(waitFor([index] { return !index->scanning() && index->notes().size() == 3; }));
        emit panel->searchInFolderRequested(dir.filePath(QStringLiteral("archive")));
        CHECK(search->scope() == QDir::cleanPath(dir.filePath(QStringLiteral("archive"))));
        search->focusSearch(QStringLiteral("home"));
        CHECK(waitFor([search] { return !search->searching() && search->results()->topLevelItemCount() > 0; }));
        for (int i = 0; i < search->results()->topLevelItemCount(); ++i) // Home.md itself isn't in the folder
            CHECK(search->results()->topLevelItem(i)->text(0).startsWith("archive/A.md"));
        search->setScope(QString());
        for (EditorTab *tab : window.findChildren<EditorTab *>())
            tab->editor()->document()->setModified(false);
        window.close();
    }
    AppSettings::instance().setValue(QString::fromLatin1(AppSettings::updateLinksKey), QStringLiteral("ask"));
}

TEST_CASE(excluded_files_stay_out_of_the_index)
{
    CHECK(NoteIndex::isExcluded(QStringLiteral("archive/a.md"), {"archive"}));
    CHECK(NoteIndex::isExcluded(QStringLiteral("archive"), {"archive"}));
    CHECK(!NoteIndex::isExcluded(QStringLiteral("archived.md"), {"archive"}));
    CHECK(NoteIndex::isExcluded(QStringLiteral("drafts/old/x.md"), {"drafts/old"}));
    CHECK(!NoteIndex::isExcluded(QStringLiteral("drafts/new.md"), {"drafts/old"}));
    CHECK(NoteIndex::isExcluded(QStringLiteral("logs/run.log"), {"*.log"}));
    CHECK(NoteIndex::isExcluded(QStringLiteral("tmp-1.md"), {"tmp*"}));
    CHECK(!NoteIndex::isExcluded(QStringLiteral("notes/a.md"), {"*.log", "tmp*"}));

    QTemporaryDir dir;
    writeNote(dir.filePath(QStringLiteral("Home.md")), "[[Old]] #keep\n");
    writeNote(dir.filePath(QStringLiteral("archive/Old.md")), "#gone [[Home]]\n");
    writeNote(dir.filePath(QStringLiteral("debug.log")), "x\n");
    NoteIndex index;
    index.setExcluded({QStringLiteral("archive/"), QStringLiteral("*.log")});
    index.setRoot(dir.path());
    CHECK(waitFor([&index] { return !index.scanning() && index.notes().size() == 1; }));
    CHECK(index.files() == QStringList{QDir::cleanPath(dir.filePath(QStringLiteral("Home.md")))});
    CHECK(!index.tagCounts().contains("gone") && index.tagCounts().contains("keep"));
    CHECK(index.backlinks(dir.filePath(QStringLiteral("Home.md"))).isEmpty());
    // A save of an excluded note doesn't bring it back; clearing the list does.
    index.update(dir.filePath(QStringLiteral("archive/Old.md")), QStringLiteral("#gone\n"));
    CHECK(index.notes().size() == 1);
    index.setExcluded({});
    CHECK(waitFor([&index] { return !index.scanning() && index.notes().size() == 2; }));
}

TEST_CASE(where_new_notes_and_attachments_go)
{
    QSettings().remove(QStringLiteral("session"));
    QSettings().remove(QStringLiteral("window"));
    AppSettings &settings = AppSettings::instance();
    QTemporaryDir dir;
    writeNote(dir.filePath(QStringLiteral("Home.md")), "x\n");
    writeNote(dir.filePath(QStringLiteral("sub/Note.md")), "[[Fresh]] [[Other]]\n");
    MainWindow window;
    window.show();
    CHECK(window.openFile(dir.filePath(QStringLiteral("Home.md"))));
    CHECK(window.openFile(dir.filePath(QStringLiteral("sub/Note.md"))));
    MarkdownEditor *editor = nullptr;
    for (EditorTab *tab : window.findChildren<EditorTab *>()) {
        if (tab->filePath().endsWith(u"sub/Note.md"))
            editor = tab->editor();
    }
    CHECK(editor != nullptr);
    if (!editor)
        return;
    const auto follow = [editor](const QString &link) {
        QTextCursor cursor(editor->document());
        cursor.setPosition(int(editor->markdown().indexOf(link)) + 3);
        editor->setTextCursor(cursor);
        QKeyEvent press(QEvent::KeyPress, Qt::Key_Return, Qt::AltModifier);
        QApplication::sendEvent(editor, &press);
    };
    // A given folder (made if needed); then the current note's folder.
    settings.setValue(QString::fromLatin1(AppSettings::newNoteLocationKey), QStringLiteral("folder"));
    settings.setValue(QString::fromLatin1(AppSettings::newNoteFolderKey), QStringLiteral("Inbox"));
    follow(QStringLiteral("[[Fresh]]"));
    CHECK(QFile::exists(dir.filePath(QStringLiteral("Inbox/Fresh.md"))));
    for (EditorTab *tab : window.findChildren<EditorTab *>()) {
        if (tab->filePath().endsWith(u"sub/Note.md"))
            window.openFile(tab->filePath());
    }
    settings.setValue(QString::fromLatin1(AppSettings::newNoteLocationKey), QStringLiteral("current"));
    follow(QStringLiteral("[[Other]]"));
    CHECK(QFile::exists(dir.filePath(QStringLiteral("sub/Other.md"))));
    settings.setValue(QString::fromLatin1(AppSettings::newNoteLocationKey), QStringLiteral("root"));

    // Pasted images: next to the note, or in a folder of the open folder.
    QImage picture(20, 20, QImage::Format_RGB32);
    picture.fill(Qt::blue);
    settings.setValue(QString::fromLatin1(AppSettings::attachmentLocationKey), QStringLiteral("same"));
    QGuiApplication::clipboard()->setImage(picture);
    editor->moveCursor(QTextCursor::End);
    editor->paste();
    CHECK(QDir(dir.filePath(QStringLiteral("sub"))).entryList({QStringLiteral("pasted-image-*.png")}).size() == 1);
    settings.setValue(QString::fromLatin1(AppSettings::attachmentLocationKey), QStringLiteral("root"));
    QGuiApplication::clipboard()->setImage(picture);
    editor->paste();
    CHECK(QDir(dir.filePath(QStringLiteral("assets"))).entryList({QStringLiteral("pasted-image-*.png")}).size() == 1);
    CHECK(editor->markdown().contains("![[assets/pasted-image-")); // linked from the note, as Obsidian does
    settings.setValue(QString::fromLatin1(AppSettings::attachmentLocationKey), QStringLiteral("subfolder"));

    // The folder is in Open Recent.
    CHECK(RecentFiles::folders().value(0) == QDir(dir.path()).absolutePath());
    for (EditorTab *tab : window.findChildren<EditorTab *>())
        tab->editor()->document()->setModified(false);
    window.close();
}

#include "app/Bookmarks.h"

#include <QListWidget>

TEST_CASE(bookmark_groups)
{
    QSettings().remove(QStringLiteral("bookmarks"));
    QTemporaryDir dir;
    const QString a = dir.filePath(QStringLiteral("a.md")), b = dir.filePath(QStringLiteral("b.md")), c = dir.filePath(QStringLiteral("c.md"));
    for (const QString &path : {a, b, c})
        writeNote(path, "x");
    Bookmarks::add(a);
    Bookmarks::add(b);
    Bookmarks::add(Bookmarks::searchKey(QStringLiteral("tag:x")));
    Bookmarks::addGroup(QStringLiteral("Work"));
    Bookmarks::moveToGroup(b, QStringLiteral("Work"));
    Bookmarks::moveToGroup(c, QStringLiteral("Work")); // not bookmarked yet: added there
    CHECK(Bookmarks::groups() == QStringList{QStringLiteral("Work")});
    CHECK(Bookmarks::groupOf(b) == QStringLiteral("Work"));
    CHECK(Bookmarks::groupOf(c) == QStringLiteral("Work"));
    CHECK(Bookmarks::groupOf(a).isEmpty());
    CHECK(Bookmarks::list().indexOf(Bookmarks::groupKey(QStringLiteral("Work"))) == 2); // after the ungrouped ones

    BookmarksPanel panel;
    auto *list = panel.list();
    CHECK(list && list->count() == 5);
    if (list) {
        CHECK(list->item(2)->text() == QStringLiteral("▾ Work"));
        Bookmarks::setCollapsed(QStringLiteral("Work"), true);
        emit list->itemClicked(list->item(2)); // unfolds again
        CHECK(!Bookmarks::isCollapsed(QStringLiteral("Work")));
        emit list->itemClicked(list->item(2));
        CHECK(Bookmarks::isCollapsed(QStringLiteral("Work")) && list->item(3)->isHidden());
    }

    Bookmarks::renameGroup(QStringLiteral("Work"), QStringLiteral("Job"));
    CHECK(Bookmarks::groupOf(b) == QStringLiteral("Job") && Bookmarks::isCollapsed(QStringLiteral("Job")));
    Bookmarks::moveToGroup(b, {});
    CHECK(Bookmarks::groupOf(b).isEmpty());
    Bookmarks::removeGroup(QStringLiteral("Job"));
    CHECK(Bookmarks::groups().isEmpty());
    CHECK(Bookmarks::contains(c) && Bookmarks::groupOf(c).isEmpty()); // its bookmarks stay
    // Moving files still updates grouped bookmarks; groups aren't paths.
    Bookmarks::addGroup(QStringLiteral("G"));
    Bookmarks::moveToGroup(a, QStringLiteral("G"));
    Bookmarks::moved(a, dir.filePath(QStringLiteral("z.md")));
    CHECK(Bookmarks::groupOf(dir.filePath(QStringLiteral("z.md"))) == QStringLiteral("G"));
    Bookmarks::removed(dir.path());
    CHECK(Bookmarks::groups() == QStringList{QStringLiteral("G")});
    QSettings().remove(QStringLiteral("bookmarks"));
}

#include <QLineEdit>

TEST_CASE(explorer_filter_finds_names_in_closed_folders)
{
    QTemporaryDir dir;
    writeNote(dir.filePath(QStringLiteral("Apple pie.md")), "x");
    writeNote(dir.filePath(QStringLiteral("Banana.md")), "x");
    writeNote(dir.filePath(QStringLiteral("deep/er/Green apple.md")), "x");
    writeNote(dir.filePath(QStringLiteral("other/Cherry.md")), "x");

    const QSet<QString> found = FolderPanel::filterMatches(dir.path(), QStringLiteral("APPLE"), 100);
    CHECK(found.contains(dir.filePath(QStringLiteral("Apple pie.md"))));
    CHECK(found.contains(dir.filePath(QStringLiteral("deep/er/Green apple.md"))));
    CHECK(found.contains(dir.filePath(QStringLiteral("deep"))) && found.contains(dir.filePath(QStringLiteral("deep/er"))));
    CHECK(!found.contains(dir.filePath(QStringLiteral("other"))) && found.size() == 4);
    CHECK(FolderPanel::filterMatches(dir.path(), QStringLiteral("green app"), 100).size() == 3); // every word
    CHECK(FolderPanel::filterMatches(dir.path(), QStringLiteral(".md"), 100).isEmpty()); // the hidden suffix isn't a name
    CHECK(FolderPanel::filterMatches(dir.path(), QStringLiteral("a"), 1).size() <= 3);

    FolderPanel panel;
    panel.resize(300, 500);
    panel.setRootPath(dir.path());
    CHECK(waitFor([&] { return shownNames(panel).size() == 4; }));
    panel.filterField()->setText(QStringLiteral("apple"));
    CHECK(waitFor([&] {
        QStringList names = shownNames(panel);
        names.sort();
        return names == QStringList{QStringLiteral("Apple pie"), QStringLiteral("deep")};
    }));
    // The folder with a match opens, down to it.
    QTreeView *tree = panel.tree();
    const QModelIndex root = tree->rootIndex();
    QModelIndex deep;
    for (int row = 0; row < tree->model()->rowCount(root); ++row) {
        if (tree->model()->index(row, 0, root).data().toString() == QStringLiteral("deep"))
            deep = tree->model()->index(row, 0, root);
    }
    CHECK(waitFor([&] { return deep.isValid() && tree->isExpanded(deep) && tree->model()->rowCount(deep) == 1; }));
    panel.filterField()->clear();
    CHECK(waitFor([&] { return shownNames(panel).size() == 4; }));
}

TEST_CASE(deleting_to_the_folder_trash_without_asking)
{
    QTemporaryDir dir;
    // The folder itself is inside a hidden one: still shown, only dot names inside it are hidden.
    const QString root = dir.filePath(QStringLiteral(".hidden/notes"));
    writeNote(root + QStringLiteral("/a.md"), "a");
    writeNote(root + QStringLiteral("/b.md"), "b");
    writeNote(root + QStringLiteral("/.obsidian/app.json"), "{}");
    AppSettings::instance().setValue(QLatin1String(AppSettings::deleteToKey), QStringLiteral("folder"));
    AppSettings::instance().setValue(QLatin1String(AppSettings::confirmDeleteKey), false);
    QSettings().remove(QStringLiteral("session"));
    QSettings().remove(QStringLiteral("window"));
    {
        MainWindow window;
        window.show();
        window.openFolder(root);
        auto *panel = window.findChild<FolderPanel *>(QStringLiteral("filesPanel"));
        CHECK(panel && waitFor([&] { return shownNames(*panel).size() == 2; })); // no .obsidian
        if (!panel)
            return;
        emit panel->deleteRequested(root + QStringLiteral("/a.md"));
        CHECK(!QFile::exists(root + QStringLiteral("/a.md")));
        CHECK(readText(root + QStringLiteral("/.trash/a.md")) == QStringLiteral("a"));
        // A second "a.md" gets a number there.
        writeNote(root + QStringLiteral("/a.md"), "again");
        emit panel->deleteManyRequested({root + QStringLiteral("/a.md"), root + QStringLiteral("/b.md")});
        CHECK(readText(root + QStringLiteral("/.trash/a 1.md")) == QStringLiteral("again"));
        CHECK(QFile::exists(root + QStringLiteral("/.trash/b.md")));
        CHECK(waitFor([&] { return shownNames(*panel).isEmpty(); })); // .trash isn't shown

        AppSettings::instance().setValue(QLatin1String(AppSettings::deleteToKey), QStringLiteral("permanent"));
        writeNote(root + QStringLiteral("/c.md"), "c");
        emit panel->deleteRequested(root + QStringLiteral("/c.md"));
        CHECK(!QFile::exists(root + QStringLiteral("/c.md")) && !QFile::exists(root + QStringLiteral("/.trash/c.md")));
    }
    QSettings().remove(QLatin1String(AppSettings::deleteToKey));
    QSettings().remove(QLatin1String(AppSettings::confirmDeleteKey));
}

#include <QCheckBox>
#include <QMessageBox>
#include <QPushButton>
#include <QTimer>

TEST_CASE(deleting_a_note_with_its_own_attachments)
{
    QTemporaryDir dir;
    const QString root = dir.path();
    writeNote(root + QStringLiteral("/Note.md"), "![[only.png]]\n![[shared.png]]\n[[Other]]\n");
    writeNote(root + QStringLiteral("/Other.md"), "![[shared.png]]\n");
    writeNote(root + QStringLiteral("/only.png"), "png");
    writeNote(root + QStringLiteral("/shared.png"), "png");
    AppSettings::instance().setValue(QLatin1String(AppSettings::deleteToKey), QStringLiteral("permanent"));
    QSettings().remove(QStringLiteral("session"));
    QSettings().remove(QStringLiteral("window"));
    MainWindow window;
    window.show();
    window.openFolder(root);
    auto *panel = window.findChild<FolderPanel *>(QStringLiteral("filesPanel"));
    auto *index = window.findChild<NoteIndex *>();
    CHECK(panel && index && waitFor([&] { return !index->scanning() && index->notes().size() == 2; }));
    if (!panel || !index)
        return;
    QString offered;
    auto *timer = new QTimer;
    timer->setInterval(10);
    QObject::connect(timer, &QTimer::timeout, [timer, &offered] {
        QMessageBox *box = nullptr;
        for (QWidget *w : QApplication::topLevelWidgets())
            box = w->isVisible() && qobject_cast<QMessageBox *>(w) ? static_cast<QMessageBox *>(w) : box;
        if (!box)
            return;
        timer->stop();
        timer->deleteLater();
        if (auto *also = box->findChild<QCheckBox *>(QStringLiteral("deleteAttachments"))) {
            offered = also->text();
            also->setChecked(true);
        }
        for (QAbstractButton *button : box->buttons()) {
            if (box->buttonRole(button) == QMessageBox::DestructiveRole)
                button->click();
        }
    });
    timer->start();
    emit panel->deleteRequested(root + QStringLiteral("/Note.md"));
    CHECK(offered == QStringLiteral("Also delete 1 attachment only this note uses"));
    CHECK(!QFile::exists(root + QStringLiteral("/Note.md")));
    CHECK(!QFile::exists(root + QStringLiteral("/only.png")));
    CHECK(QFile::exists(root + QStringLiteral("/shared.png"))); // another note shows it
    QSettings().remove(QLatin1String(AppSettings::deleteToKey));
}
