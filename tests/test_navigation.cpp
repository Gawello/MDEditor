#include "TestHarness.h"
#include "app/EditorTab.h"
#include "app/MainWindow.h"
#include "app/NavigationHistory.h"
#include "app/TabCloseButton.h"
#include "editor/MarkdownEditor.h"
#include "panels/SearchPanel.h"

#include <QAction>
#include <QApplication>
#include <QElapsedTimer>
#include <QFile>
#include <QMouseEvent>
#include <QSettings>
#include <QTabBar>
#include <QTabWidget>
#include <QTemporaryDir>
#include <QTextBlock>
#include <QTextCursor>

namespace {

using Place = NavigationHistory::Place;

void writeFile(const QString &path, const QByteArray &data)
{
    QFile file(path);
    CHECK(file.open(QIODevice::WriteOnly));
    file.write(data);
}

QAction *action(MainWindow &window, const QString &text)
{
    for (QAction *candidate : window.findChildren<QAction *>()) {
        if (QString(candidate->text()).remove(u'&') == text)
            return candidate;
    }
    return nullptr;
}

QTabWidget *pane(MainWindow &window)
{
    for (QTabWidget *candidate : window.findChildren<QTabWidget *>()) {
        if (candidate->isVisibleTo(&window))
            return candidate;
    }
    return nullptr;
}

EditorTab *current(MainWindow &window)
{
    return qobject_cast<EditorTab *>(pane(window)->currentWidget());
}

QString currentPath(MainWindow &window)
{
    EditorTab *tab = current(window);
    return tab ? tab->filePath() : QString();
}

int cursorPosition(MainWindow &window)
{
    return current(window)->editor()->textCursor().position();
}

void moveCursor(MainWindow &window, int position)
{
    MarkdownEditor *editor = current(window)->editor();
    QTextCursor cursor(editor->document());
    cursor.setPosition(position);
    editor->setTextCursor(cursor);
}

// Three notes with enough text to put the cursor somewhere.
struct Notes {
    QTemporaryDir dir;
    QString a, b, c, d;
    Notes()
    {
        a = dir.filePath(QStringLiteral("a.md"));
        b = dir.filePath(QStringLiteral("b.md"));
        c = dir.filePath(QStringLiteral("c.md"));
        d = dir.filePath(QStringLiteral("d.md"));
        for (const QString &path : {a, b, c, d})
            writeFile(path, "# Title\n\nfirst line\nsecond line\nthird line\n");
    }
};

void closeQuietly(MainWindow &window)
{
    for (EditorTab *tab : window.findChildren<EditorTab *>())
        tab->editor()->document()->setModified(false);
    window.close();
}

} // namespace

TEST_CASE(navigation_history_list)
{
    NavigationHistory history;
    CHECK(!history.canGoBack() && !history.canGoForward());
    history.visit({"/n/a.md", 0});
    history.visit({"/n/a.md", 5}); // moving inside a file isn't a new place
    CHECK(history.places().size() == 1 && history.places()[0].position == 5);
    history.visit({"/n/b.md", 1});
    history.visit({"/n/b.md", 9, }, true); // a jump inside the file is
    CHECK(history.places().size() == 3);
    history.visit({"/n/b.md", 9}, true); // ...unless it lands where the cursor is
    CHECK(history.places().size() == 3);

    CHECK((history.back() == Place{"/n/b.md", 1}));
    CHECK((history.back() == Place{"/n/a.md", 5}));
    CHECK(!history.back().has_value() && !history.canGoBack());
    CHECK((history.forward() == Place{"/n/b.md", 1}));
    history.updatePosition("/n/b.md", 3);
    history.updatePosition("/n/a.md", 7); // not the current place: ignored
    CHECK(history.places()[1].position == 3 && history.places()[0].position == 5);

    // A new place drops the forward entries.
    history.visit({"/n/c.md", 0});
    CHECK(history.places().size() == 3 && !history.canGoForward());
    CHECK(history.places()[2].path == "/n/c.md");

    // Renaming a folder moves its entries; deleting removes them and keeps the index sensible.
    history.visit({"/n/sub/d.md", 0});
    history.rename("/n/sub", "/n/other");
    CHECK(history.places()[3].path == "/n/other/d.md");
    history.rename("/n/a.md", "/n/z.md");
    CHECK(history.places()[0].path == "/n/z.md");
    history.remove("/n/other");
    CHECK(history.places().size() == 3 && history.index() == 2);
    history.remove("/n/b.md"); // z c: the index stays on c
    CHECK(history.places().size() == 2 && history.index() == 1 && history.places()[1].path == "/n/c.md");
    history.remove("/n/c.md");
    CHECK(history.places().size() == 1 && history.index() == 0);
    history.remove("/n/z.md");
    CHECK(history.places().isEmpty() && history.index() == -1 && !history.canGoBack());

    // Two places that meet after a removal and are the same become one.
    history.visit({"/n/a.md", 0});
    history.visit({"/n/b.md", 0});
    history.visit({"/n/a.md", 0});
    history.remove("/n/b.md");
    CHECK(history.places().size() == 1 && history.index() == 0);

    // At most maxPlaces entries.
    NavigationHistory longOne;
    for (int i = 0; i < NavigationHistory::maxPlaces + 20; ++i)
        longOne.visit({QStringLiteral("/n/%1.md").arg(i), 0});
    CHECK(longOne.places().size() == NavigationHistory::maxPlaces);
    CHECK(longOne.index() == NavigationHistory::maxPlaces - 1);
    CHECK(longOne.places().front().path == "/n/20.md");
}

TEST_CASE(back_and_forward_between_notes)
{
    Notes notes;
    QSettings().remove(QStringLiteral("session"));
    MainWindow window;
    window.show();
    QAction *back = action(window, QStringLiteral("Back"));
    QAction *forward = action(window, QStringLiteral("Forward"));
    CHECK(back && forward);
    CHECK(!back->isEnabled());

    CHECK(window.openFile(notes.a));
    moveCursor(window, 12);
    CHECK(window.openFile(notes.b));
    moveCursor(window, 20);
    CHECK(window.openFile(notes.c));
    CHECK(back->isEnabled() && !forward->isEnabled());

    back->trigger();
    CHECK(currentPath(window) == notes.b && cursorPosition(window) == 20);
    back->trigger();
    CHECK(currentPath(window) == notes.a && cursorPosition(window) == 12);
    CHECK(!back->isEnabled() && forward->isEnabled());
    moveCursor(window, 3); // remembered when leaving with Forward
    forward->trigger();
    CHECK(currentPath(window) == notes.b);
    back->trigger();
    CHECK(currentPath(window) == notes.a && cursorPosition(window) == 3);
    forward->trigger();
    forward->trigger();
    CHECK(currentPath(window) == notes.c && !forward->isEnabled());

    // Switching tabs is navigation too.
    pane(window)->setCurrentIndex(0);
    CHECK(currentPath(window) == notes.a);
    back->trigger();
    CHECK(currentPath(window) == notes.c);

    // Opening something new drops the forward entries.
    back->trigger();
    CHECK(currentPath(window) == notes.b);
    CHECK(window.openFile(notes.d));
    CHECK(!forward->isEnabled());
    back->trigger();
    CHECK(currentPath(window) == notes.b);

    // The mouse's back button.
    QWidget *viewport = current(window)->editor()->viewport();
    QMouseEvent press(QEvent::MouseButtonPress, QPointF(5, 5), viewport->mapToGlobal(QPointF(5, 5)),
                      Qt::ForwardButton, Qt::ForwardButton, Qt::NoModifier);
    QApplication::sendEvent(viewport, &press);
    CHECK(currentPath(window) == notes.d);
    closeQuietly(window);
}

TEST_CASE(back_skips_deleted_notes_and_follows_renames)
{
    Notes notes;
    QSettings().remove(QStringLiteral("session"));
    MainWindow window;
    window.show();
    QAction *back = action(window, QStringLiteral("Back"));
    CHECK(window.openFile(notes.a));
    CHECK(window.openFile(notes.b));
    CHECK(window.openFile(notes.c));
    // b is gone from the disk (its tab closed): Back goes straight to a.
    pane(window)->setCurrentIndex(1);
    action(window, QStringLiteral("Close Tab"))->trigger();
    QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
    CHECK(QFile::remove(notes.b));
    pane(window)->setCurrentWidget(pane(window)->widget(pane(window)->count() - 1));
    CHECK(currentPath(window) == notes.c);
    back->trigger();
    CHECK(currentPath(window) == notes.a);

    // A search result is a jump, even in the same note: Back returns to where the cursor was.
    moveCursor(window, 2);
    auto *search = window.findChild<SearchPanel *>();
    CHECK(search != nullptr);
    emit search->openRequested(notes.a, 4, 0, 5);
    CHECK(currentPath(window) == notes.a);
    CHECK(current(window)->editor()->textCursor().block().blockNumber() == 4);
    back->trigger();
    CHECK(currentPath(window) == notes.a && cursorPosition(window) == 2);
    closeQuietly(window);
}

TEST_CASE(reopen_closed_tab)
{
    Notes notes;
    QSettings().remove(QStringLiteral("session"));
    MainWindow window;
    window.show();
    QAction *reopen = action(window, QStringLiteral("Reopen Closed Tab"));
    QAction *close = action(window, QStringLiteral("Close Tab"));
    CHECK(reopen && !reopen->isEnabled());
    CHECK(window.openFile(notes.a));
    CHECK(window.openFile(notes.b));
    moveCursor(window, 25);
    close->trigger();
    QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
    CHECK(currentPath(window) == notes.a && reopen->isEnabled());

    reopen->trigger();
    CHECK(currentPath(window) == notes.b && cursorPosition(window) == 25);
    CHECK(pane(window)->count() == 2 && !reopen->isEnabled());

    // Closed tabs whose file is gone are skipped.
    close->trigger(); // b
    QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
    close->trigger(); // a: the window keeps an empty tab
    QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
    CHECK(QFile::remove(notes.a));
    reopen->trigger();
    CHECK(currentPath(window) == notes.b);
    CHECK(!reopen->isEnabled());
    closeQuietly(window);
}

TEST_CASE(go_to_tab_by_number)
{
    Notes notes;
    QSettings().remove(QStringLiteral("session"));
    MainWindow window;
    window.show();
    CHECK(window.openFile(notes.a));
    CHECK(window.openFile(notes.b));
    CHECK(window.openFile(notes.c));
    action(window, QStringLiteral("Go to Tab 1"))->trigger();
    CHECK(pane(window)->currentIndex() == 0);
    action(window, QStringLiteral("Go to Last Tab"))->trigger();
    CHECK(pane(window)->currentIndex() == 2);
    action(window, QStringLiteral("Go to Tab 2"))->trigger();
    CHECK(pane(window)->currentIndex() == 1);
    action(window, QStringLiteral("Go to Tab 5"))->trigger(); // no such tab: nothing happens
    CHECK(pane(window)->currentIndex() == 1);
    CHECK(action(window, QStringLiteral("Go to Tab 1"))->shortcut() == QKeySequence(Qt::CTRL | Qt::Key_1));
    closeQuietly(window);
}

TEST_CASE(back_crosses_split_panes)
{
    Notes notes;
    QSettings().remove(QStringLiteral("session"));
    MainWindow window;
    window.show();
    CHECK(window.openFile(notes.a));
    CHECK(window.openFile(notes.b));
    action(window, QStringLiteral("Split Right"))->trigger(); // b, twinned in a new right pane
    QList<QTabWidget *> panes;
    for (QTabWidget *candidate : window.findChildren<QTabWidget *>()) {
        if (candidate->isVisibleTo(&window))
            panes << candidate;
    }
    CHECK(panes.size() == 2);
    // The new pane holds b's twin and is current: c opens there.
    const auto paneWith = [&panes](const QString &path) -> QTabWidget * {
        for (QTabWidget *candidate : panes) {
            for (int i = 0; i < candidate->count(); ++i) {
                if (qobject_cast<EditorTab *>(candidate->widget(i))->filePath() == path
                    && candidate->count() == 1)
                    return candidate;
            }
        }
        return nullptr;
    };
    QTabWidget *right = paneWith(notes.b);
    CHECK(right != nullptr);
    QTabWidget *left = panes.value(0) == right ? panes.value(1) : panes.value(0);
    CHECK(window.openFile(notes.c));
    CHECK(right->count() == 2 && qobject_cast<EditorTab *>(right->currentWidget())->filePath() == notes.c);

    QAction *back = action(window, QStringLiteral("Back"));
    back->trigger(); // b: the right pane's twin
    CHECK(qobject_cast<EditorTab *>(right->currentWidget())->filePath() == notes.b);
    back->trigger(); // a, in the left pane
    back->trigger(); // nothing before a
    CHECK(qobject_cast<EditorTab *>(left->currentWidget())->filePath() == notes.a);
    CHECK(window.findChildren<EditorTab *>().size() == 4); // Back never opens duplicates
    closeQuietly(window);
}

TEST_CASE(pinned_tabs)
{
    Notes notes;
    QSettings().remove(QStringLiteral("session"));
    QSettings().remove(QStringLiteral("window"));
    {
        MainWindow window;
        window.show();
        CHECK(window.openFile(notes.a));
        CHECK(window.openFile(notes.b));
        CHECK(window.openFile(notes.c));
        QTabWidget *tabs = pane(window);
        auto tabAt = [tabs](int i) { return qobject_cast<EditorTab *>(tabs->widget(i)); };

        // Pin a: Ctrl+W, middle click and Close All leave it open.
        action(window, QStringLiteral("Go to Tab 1"))->trigger();
        action(window, QStringLiteral("Toggle Pin Tab"))->trigger();
        CHECK(tabAt(0)->isPinned());
        auto *button = qobject_cast<TabCloseButton *>(tabs->tabBar()->tabButton(0, QTabBar::RightSide));
        CHECK(button && button->isPinned());
        action(window, QStringLiteral("Close Tab"))->trigger();
        QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
        CHECK(tabs->count() == 3);

        const QPoint middle = tabs->tabBar()->tabRect(0).center();
        QMouseEvent release(QEvent::MouseButtonRelease, middle, tabs->tabBar()->mapToGlobal(middle), Qt::MiddleButton,
                            Qt::NoButton, Qt::NoModifier);
        QApplication::sendEvent(tabs->tabBar(), &release);
        CHECK(tabs->count() == 3);

        window.closeTabs(tabs, [](EditorTab *) { return true; });
        QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
        CHECK(tabs->count() == 1 && tabAt(0)->filePath() == notes.a);

        // A pinned tab is never reused for another file, even an empty one.
        CHECK(window.openFile(notes.b));
        CHECK(tabs->count() == 2);
        CHECK(window.openFile(notes.c));
        CHECK(tabs->count() == 3);
        action(window, QStringLiteral("Go to Tab 3"))->trigger();
        action(window, QStringLiteral("Toggle Pin Tab"))->trigger(); // c pinned too

        // The pin button unpins; then the button closes again.
        button = qobject_cast<TabCloseButton *>(tabs->tabBar()->tabButton(2, QTabBar::RightSide));
        button->click();
        CHECK(!tabAt(2)->isPinned() && !button->isPinned() && tabs->count() == 3);
        button->click();
        QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
        CHECK(tabs->count() == 2);
        action(window, QStringLiteral("Go to Tab 2"))->trigger();
        action(window, QStringLiteral("Toggle Pin Tab"))->trigger(); // b pinned

        // An explicit close (the tab menu's Close) closes a pinned tab; reopening pins it again.
        CHECK(window.closeTab(tabAt(1)));
        QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
        CHECK(tabs->count() == 1);
        action(window, QStringLiteral("Reopen Closed Tab"))->trigger();
        CHECK(currentPath(window) == notes.b && current(window)->isPinned());
        closeQuietly(window);
    }
    // The session keeps the pins.
    MainWindow window;
    window.show();
    window.restoreSession({});
    QTabWidget *tabs = pane(window);
    CHECK(tabs->count() == 2);
    for (int i = 0; i < tabs->count(); ++i) {
        auto *tab = qobject_cast<EditorTab *>(tabs->widget(i));
        CHECK(tab->isPinned());
        auto *button = qobject_cast<TabCloseButton *>(tabs->tabBar()->tabButton(i, QTabBar::RightSide));
        CHECK(button && button->isPinned());
    }
    closeQuietly(window);
}

TEST_CASE(workspaces_save_and_open_layouts)
{
    Notes notes;
    QSettings().remove(QStringLiteral("session"));
    QSettings().remove(QStringLiteral("window"));
    QSettings().remove(QLatin1String(MainWindow::workspacesKey));
    MainWindow window;
    window.show();
    CHECK(window.openFile(notes.a));
    CHECK(window.openFile(notes.b));
    window.setPinned(current(window), true); // b
    moveCursor(window, 12);
    window.saveWorkspace(QStringLiteral("Writing"));
    CHECK(MainWindow::workspaces() == QStringList{QStringLiteral("Writing")});

    // Something else open: loading closes it.
    CHECK(window.openFile(notes.c));
    CHECK(window.openFile(notes.d));
    window.saveWorkspace(QStringLiteral("Other & more"));
    CHECK(MainWindow::workspaces() == (QStringList{QStringLiteral("Other & more"), QStringLiteral("Writing")}));

    CHECK(window.loadWorkspace(QStringLiteral("Writing")));
    QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
    QTabWidget *tabs = pane(window);
    CHECK(tabs->count() == 2);
    CHECK(qobject_cast<EditorTab *>(tabs->widget(0))->filePath() == notes.a);
    CHECK(qobject_cast<EditorTab *>(tabs->widget(1))->filePath() == notes.b);
    CHECK(!qobject_cast<EditorTab *>(tabs->widget(0))->isPinned());
    CHECK(qobject_cast<EditorTab *>(tabs->widget(1))->isPinned());
    CHECK(currentPath(window) == notes.b);
    CHECK(window.findChildren<EditorTab *>().size() == 2); // the others are gone

    CHECK(window.loadWorkspace(QStringLiteral("Other & more")));
    QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
    CHECK(pane(window)->count() == 4 && currentPath(window) == notes.d);
    CHECK(!window.loadWorkspace(QStringLiteral("Missing")));

    window.deleteWorkspace(QStringLiteral("Other & more"));
    CHECK(MainWindow::workspaces() == QStringList{QStringLiteral("Writing")});
    QSettings().remove(QLatin1String(MainWindow::workspacesKey));
    closeQuietly(window);
}

#include "panels/FootnotesPanel.h"

#include <QTreeWidget>

TEST_CASE(footnotes_panel_lists_and_jumps)
{
    QTemporaryDir dir;
    const QString path = dir.filePath(QStringLiteral("f.md"));
    QFile file(path);
    CHECK(file.open(QIODevice::WriteOnly));
    file.write("One[^a] and two[^b].\n\nMore[^a].\n\n[^a]: First.\n[^b]: Second.\n");
    file.close();
    QSettings().remove(QStringLiteral("session"));
    QSettings().remove(QStringLiteral("window"));
    MainWindow window;
    window.resize(1000, 700);
    window.show();
    CHECK(window.openFile(path));
    QAction *toggle = nullptr;
    for (QAction *a : window.findChildren<QAction *>()) {
        if (a->text() == QStringLiteral("Footnotes"))
            toggle = a;
    }
    CHECK(toggle != nullptr);
    if (!toggle)
        return;
    toggle->trigger();
    auto *panel = window.findChild<FootnotesPanel *>(QStringLiteral("footnotes"));
    CHECK(panel && panel->isVisible());
    if (!panel)
        return;
    QTreeWidget *tree = panel->tree();
    CHECK(tree->topLevelItemCount() == 2);
    CHECK(tree->topLevelItem(0)->text(0) == QStringLiteral("[a] First."));
    CHECK(tree->topLevelItem(0)->childCount() == 3); // two references and the definition
    EditorTab *tab = nullptr;
    for (EditorTab *t : window.findChildren<EditorTab *>())
        tab = t->filePath() == QFileInfo(path).absoluteFilePath() ? t : tab;
    CHECK(tab != nullptr);
    emit tree->itemClicked(tree->topLevelItem(0)->child(1), 0);
    CHECK(tab->editor()->textCursor().blockNumber() == 2);
    emit tree->itemClicked(tree->topLevelItem(1)->child(1), 0);
    CHECK(tab->editor()->textCursor().blockNumber() == 5);
}

#include "app/PaletteDialog.h"

#include <QDateTime>

TEST_CASE(small_obsidian_commands)
{
    QTemporaryDir dir;
    for (const char *name : {"a.md", "b.md", "c.md"}) {
        QFile file(dir.filePath(QString::fromLatin1(name)));
        CHECK(file.open(QIODevice::WriteOnly));
        file.write("x\n");
    }
    QSettings().remove(QStringLiteral("session"));
    QSettings().remove(QStringLiteral("window"));
    MainWindow window;
    window.show();
    window.openFolder(dir.path());
    QElapsedTimer wait;
    wait.start();
    while (wait.elapsed() < 3000) {
        QApplication::processEvents();
        if (window.findChildren<EditorTab *>().size() >= 1 && QDir(dir.path()).entryList({QStringLiteral("*.md")}).size() == 3)
            break;
    }
    const auto action = [&](const QString &text) -> QAction * {
        for (QAction *a : window.findChildren<QAction *>()) {
            if (QString(a->text()).section(u'\t', 0, 0).remove(u'&') == text)
                return a;
        }
        return nullptr;
    };

    // Random note: one of the folder's notes, not the one shown.
    CHECK(window.openFile(dir.filePath(QStringLiteral("a.md"))));
    QApplication::processEvents();
    for (int i = 0; i < 5; ++i) {
        window.openRandomNote();
        const QList<EditorTab *> tabs = window.findChildren<EditorTab *>();
        CHECK(tabs.size() >= 1);
    }
    bool openedOther = false;
    for (EditorTab *tab : window.findChildren<EditorTab *>())
        openedOther = openedOther || tab->filePath().endsWith(QStringLiteral("b.md")) || tab->filePath().endsWith(QStringLiteral("c.md"));
    CHECK(openedOther);

    // Unique note: named by the minute, a free name each time.
    const QString first = window.newUniqueNote();
    const QString second = window.newUniqueNote();
    CHECK(QFileInfo(first).completeBaseName().size() == 12);
    CHECK(QFileInfo(first).completeBaseName().startsWith(QDateTime::currentDateTime().toString(QStringLiteral("yyyyMMdd"))));
    CHECK(first != second && QFile::exists(first) && QFile::exists(second));

    // Insert ▸ Current Date / Time.
    EditorTab *tab = nullptr;
    for (EditorTab *t : window.findChildren<EditorTab *>())
        tab = t->filePath() == second ? t : tab;
    CHECK(tab != nullptr);
    QList<QAction *> dates;
    for (QAction *a : window.findChildren<QAction *>()) {
        if (QString(a->text()).remove(u'&') == QStringLiteral("Current Date"))
            dates << a;
    }
    CHECK(!dates.isEmpty());
    if (tab && !dates.isEmpty()) {
        tab->editor()->setFocus();
        dates.front()->trigger();
        CHECK(tab->editor()->markdown() == QDate::currentDate().toString(QStringLiteral("yyyy-MM-dd")));
        tab->editor()->document()->setModified(false);
    }

    // Full screen and always on top.
    CHECK(action(QStringLiteral("Full Screen")) && action(QStringLiteral("Always on Top")));
    action(QStringLiteral("Always on Top"))->trigger();
    CHECK(window.windowFlags() & Qt::WindowStaysOnTopHint);
    action(QStringLiteral("Always on Top"))->trigger();
    CHECK(!(window.windowFlags() & Qt::WindowStaysOnTopHint));
    for (EditorTab *t : window.findChildren<EditorTab *>())
        t->editor()->document()->setModified(false);
}

#include "app/Bookmarks.h"

#include <QMenu>
#include <QToolButton>

TEST_CASE(tab_list_lists_and_acts_on_all_tabs)
{
    QTemporaryDir dir;
    QStringList paths;
    for (const char *name : {"one.md", "two.md", "three.md"}) {
        QFile file(dir.filePath(QString::fromLatin1(name)));
        CHECK(file.open(QIODevice::WriteOnly));
        file.write("x\n");
        paths << QFileInfo(file).absoluteFilePath();
    }
    QSettings().remove(QStringLiteral("session"));
    QSettings().remove(QStringLiteral("bookmarks"));
    MainWindow window;
    window.show();
    for (const QString &path : paths)
        CHECK(window.openFile(path));
    auto *button = window.findChild<QToolButton *>(QStringLiteral("tabList"));
    CHECK(button && button->menu());
    if (!button || !button->menu())
        return;
    QMenu *menu = button->menu();
    emit menu->aboutToShow();
    QList<QAction *> entries;
    for (QAction *a : menu->actions()) {
        if (!a->isSeparator())
            entries << a;
    }
    CHECK(entries.size() == 5); // three tabs, Bookmark All, Close All
    CHECK(entries[2]->isChecked()); // the current one
    entries[0]->trigger();
    EditorTab *current = qobject_cast<EditorTab *>(window.findChild<QTabWidget *>()->currentWidget());
    CHECK(current && current->filePath() == paths[0]);
    entries[3]->trigger(); // Bookmark All
    for (const QString &path : paths)
        CHECK(Bookmarks::contains(path));
    QSettings().remove(QStringLiteral("bookmarks"));
}

#include "app/AppSettings.h"

TEST_CASE(what_opens_at_startup)
{
    QTemporaryDir dir;
    for (const char *name : {"Home.md", "Other.md"}) {
        QFile file(dir.filePath(QString::fromLatin1(name)));
        CHECK(file.open(QIODevice::WriteOnly));
        file.write("x\n");
    }
    QSettings().remove(QStringLiteral("session"));
    QSettings().remove(QStringLiteral("window"));
    {
        MainWindow window;
        window.openFolder(dir.path());
        CHECK(window.openFile(dir.filePath(QStringLiteral("Other.md"))));
        window.close(); // the session: the folder and Other.md
    }
    const auto opened = [](MainWindow &window) {
        QStringList names;
        for (EditorTab *tab : window.findChildren<EditorTab *>())
            names << (tab->isUntitled() ? QStringLiteral("(new)") : QFileInfo(tab->filePath()).fileName());
        names.sort();
        return names;
    };
    AppSettings &settings = AppSettings::instance();
    {
        MainWindow window;
        window.restoreSession({});
        CHECK(opened(window).contains(QStringLiteral("Other.md")));
    }
    settings.setValue(QString::fromLatin1(AppSettings::startupKey), QStringLiteral("file"));
    settings.setValue(QString::fromLatin1(AppSettings::startupFileKey), QStringLiteral("Home.md"));
    {
        MainWindow window;
        window.restoreSession({});
        CHECK(opened(window) == QStringList{QStringLiteral("Home.md")});
    }
    settings.setValue(QString::fromLatin1(AppSettings::startupKey), QStringLiteral("new"));
    {
        MainWindow window;
        window.restoreSession({});
        CHECK(!opened(window).contains(QStringLiteral("Other.md")));
    }
    settings.setValue(QString::fromLatin1(AppSettings::startupKey), QStringLiteral("session"));
    QSettings().remove(QStringLiteral("session"));
}

#include <QLineEdit>
#include <QListWidget>
#include <QTimer>

TEST_CASE(quick_switcher_lists_headings)
{
    QTemporaryDir dir;
    for (const auto &[name, text] : {std::pair{"Alpha.md", "# Intro\n\ntext\n\n## Details here\n\nmore\n"},
                                     std::pair{"Beta.md", "# Beta top\n\n## Other\n"}}) {
        QFile file(dir.filePath(QString::fromLatin1(name)));
        CHECK(file.open(QIODevice::WriteOnly));
        file.write(text);
    }
    QSettings().remove(QStringLiteral("session"));
    QSettings().remove(QStringLiteral("window"));
    MainWindow window;
    window.show();
    window.openFolder(dir.path());
    CHECK(window.openFile(dir.filePath(QStringLiteral("Beta.md"))));
    QElapsedTimer wait;
    wait.start();
    while (wait.elapsed() < 3000 && window.findChildren<QObject *>().isEmpty())
        QApplication::processEvents();
    QAction *switcher = nullptr;
    for (QAction *a : window.findChildren<QAction *>()) {
        if (QString(a->text()).section(u'\t', 0, 0).remove(u'&').startsWith(QStringLiteral("Quick Switcher")))
            switcher = a;
    }
    CHECK(switcher != nullptr);
    if (!switcher)
        return;
    // Waits for the note index, then types into the dialog and picks the first row.
    const auto run = [&](const QString &query, QStringList *rows) {
        auto *timer = new QTimer;
        timer->setInterval(10);
        QObject::connect(timer, &QTimer::timeout, [timer, query, rows] {
            PaletteDialog *dialog = nullptr;
            for (QWidget *w : QApplication::topLevelWidgets())
                dialog = w->isVisible() && qobject_cast<PaletteDialog *>(w) ? static_cast<PaletteDialog *>(w) : dialog;
            if (!dialog)
                return;
            timer->stop();
            timer->deleteLater();
            dialog->searchField()->setText(query);
            for (int i = 0; i < dialog->list()->count(); ++i)
                *rows << dialog->list()->item(i)->text();
            if (dialog->list()->count() > 0)
                emit dialog->list()->itemClicked(dialog->list()->item(0));
            else
                dialog->reject();
        });
        timer->start();
        switcher->trigger();
        QApplication::processEvents();
    };
    wait.restart();
    QStringList rows;
    while (wait.elapsed() < 3000) { // the index is built in the background
        rows.clear();
        run(QStringLiteral("alp#"), &rows);
        if (rows.size() == 2)
            break;
    }
    CHECK((rows == QStringList{QStringLiteral("Intro"), QStringLiteral("Details here")}));

    rows.clear();
    run(QStringLiteral("alp#det"), &rows);
    CHECK(rows == QStringList{QStringLiteral("Details here")});
    MarkdownEditor *editor = nullptr;
    for (EditorTab *tab : window.findChildren<EditorTab *>()) {
        if (tab->filePath().endsWith(QStringLiteral("Alpha.md")))
            editor = tab->editor();
    }
    CHECK(editor && editor->textCursor().blockNumber() == 4);

    // "#" alone: the current note's headings (an unsaved change counts).
    if (editor)
        editor->textCursor().insertText(QStringLiteral("## New one\n"));
    rows.clear();
    run(QStringLiteral("#"), &rows);
    CHECK(rows.size() == 3 && rows.contains(QStringLiteral("New one")));
    if (editor) {
        editor->document()->setModified(false);
        editor->document()->undo();
        editor->document()->setModified(false);
    }
}

TEST_CASE(command_palette_puts_pinned_commands_first)
{
    QSettings().remove(QStringLiteral("session"));
    QSettings().remove(QStringLiteral("window"));
    AppSettings::instance().setValue(QStringLiteral("palette/pinned"), QStringList{QStringLiteral("View › Calendar")});
    MainWindow window;
    window.show();
    QAction *palette = nullptr;
    for (QAction *a : window.findChildren<QAction *>()) {
        if (QString(a->text()).section(u'\t', 0, 0).remove(u'&').startsWith(QStringLiteral("Command Palette")))
            palette = a;
    }
    CHECK(palette != nullptr);
    if (!palette)
        return;
    QString first, detail;
    auto *timer = new QTimer;
    timer->setInterval(10);
    QObject::connect(timer, &QTimer::timeout, [timer, &first, &detail] {
        PaletteDialog *dialog = nullptr;
        for (QWidget *w : QApplication::topLevelWidgets())
            dialog = w->isVisible() && qobject_cast<PaletteDialog *>(w) ? static_cast<PaletteDialog *>(w) : dialog;
        if (!dialog)
            return;
        timer->stop();
        timer->deleteLater();
        if (dialog->list()->count() > 0) {
            first = dialog->list()->item(0)->text();
            detail = dialog->list()->item(0)->data(Qt::UserRole + 1).toString();
        }
        dialog->reject();
    });
    timer->start();
    palette->trigger();
    QApplication::processEvents();
    CHECK(first == QStringLiteral("Calendar"));
    CHECK(detail.startsWith(QStringLiteral("📌")));
    QSettings().remove(QStringLiteral("palette/pinned"));
}
