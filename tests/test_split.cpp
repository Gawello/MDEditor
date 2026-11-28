#include "TestHarness.h"
#include "app/EditorTab.h"
#include "app/MainWindow.h"
#include "app/PopoutWindow.h"
#include "editor/MarkdownEditor.h"

#include <QAction>
#include <QApplication>
#include <QFile>
#include <QPointer>
#include <QSettings>
#include <QSplitter>
#include <QTabWidget>
#include <QTemporaryDir>
#include <QTextCursor>
#include <QTextDocument>

namespace {

void writeFile(const QString &path, const QByteArray &data)
{
    QFile file(path);
    CHECK(file.open(QIODevice::WriteOnly));
    file.write(data);
}

void type(MarkdownEditor *editor, int position, const QString &text, int remove = 0)
{
    QTextCursor cursor(editor->document());
    cursor.setPosition(position);
    cursor.setPosition(position + remove, QTextCursor::KeepAnchor);
    cursor.insertText(text);
}

} // namespace

TEST_CASE(twin_tabs_mirror_every_edit)
{
    QTemporaryDir dir;
    const QString path = dir.filePath(QStringLiteral("note.md"));
    writeFile(path, "# Title\n\n| a | b |\n| --- | --- |\n| 1 | 2 |\n\nend\n");
    EditorTab a;
    EditorTab b;
    QString error;
    CHECK(a.load(path, error));
    a.openTwin(&b);
    CHECK(b.filePath() == a.filePath());
    CHECK(b.editor()->markdown() == a.editor()->markdown());
    CHECK(!b.isModified());

    type(a.editor(), 2, QStringLiteral("New "));                // inside a line
    type(a.editor(), 0, QStringLiteral("first\nsecond\n"));     // new lines
    type(b.editor(), 3, QString(), 12);                         // a deletion across lines, from the other side
    type(b.editor(), b.editor()->document()->characterCount() - 1, QStringLiteral("\nlast")); // at the very end
    CHECK(a.editor()->markdown() == b.editor()->markdown());
    CHECK(a.isModified() && b.isModified());

    a.editor()->undo();
    a.editor()->undo();
    CHECK(a.editor()->markdown() == b.editor()->markdown());

    // A save in one counts for both.
    CHECK(a.save(path, error) == EditorTab::SaveResult::Saved);
    CHECK(!b.isModified());
    type(b.editor(), 0, QStringLiteral("x"));
    CHECK(b.save(path, error) == EditorTab::SaveResult::Saved); // no conflict: b knows the version a wrote
    CHECK(!a.isModified());

    // Formatting changes (live preview, cursor moves) aren't edits.
    a.editor()->setMarkdownMode(false);
    a.editor()->setMarkdownMode(true);
    CHECK(!a.isModified() && !b.isModified());

    b.unlinkTwin();
    type(a.editor(), 0, QStringLiteral("only a"));
    CHECK(a.editor()->markdown() != b.editor()->markdown());
}

namespace {

QAction *action(MainWindow &window, const QString &text)
{
    for (QAction *candidate : window.findChildren<QAction *>()) {
        if (QString(candidate->text()).remove(u'&') == text)
            return candidate;
    }
    return nullptr;
}

QList<QTabWidget *> panes(MainWindow &window)
{
    QList<QTabWidget *> result;
    for (QTabWidget *pane : window.findChildren<QTabWidget *>()) {
        if (pane->isVisibleTo(&window))
            result << pane;
    }
    return result;
}

} // namespace

TEST_CASE(split_view_shows_a_file_in_two_panes)
{
    QTemporaryDir dir;
    const QString path = dir.filePath(QStringLiteral("note.md"));
    writeFile(path, "hello\n");
    QSettings().remove(QStringLiteral("session"));
    {
        MainWindow window;
        window.show();
        CHECK(window.openFile(path));
        CHECK(panes(window).size() == 1);

        action(window, QStringLiteral("Split Right"))->trigger();
        CHECK(panes(window).size() == 2);
        const QList<EditorTab *> tabs = window.findChildren<EditorTab *>();
        CHECK(tabs.size() == 2);
        CHECK(tabs.size() == 2 && tabs[0]->twin() == tabs[1]);

        // An edit in one pane shows in the other; closing one view of the file asks nothing.
        tabs[1]->editor()->insertPlainText(QStringLiteral("both "));
        CHECK(tabs[0]->editor()->markdown() == tabs[1]->editor()->markdown());
        action(window, QStringLiteral("Close Tab"))->trigger();
        QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
        CHECK(window.findChildren<EditorTab *>().size() == 1);
        CHECK(panes(window).size() == 1); // the emptied pane went
        for (EditorTab *tab : window.findChildren<EditorTab *>()) {
            CHECK(tab->isModified() && !tab->twin());
            tab->editor()->document()->setModified(false); // no "unsaved changes" question on close
        }
        window.close();
    }
    QSettings().remove(QStringLiteral("session"));
}

namespace {

EditorTab *shown(QTabWidget *pane)
{
    return qobject_cast<EditorTab *>(pane->currentWidget());
}

QSplitter *rootSplitter(MainWindow &window)
{
    // The splitter holding the panes: the innermost one that has every pane in it.
    const qsizetype all = window.findChildren<QTabWidget *>().size();
    QSplitter *found = nullptr;
    for (QSplitter *splitter : window.findChildren<QSplitter *>()) {
        if (splitter->findChildren<QTabWidget *>().size() == all && (!found || found->isAncestorOf(splitter)))
            found = splitter;
    }
    return found;
}

} // namespace

TEST_CASE(any_number_of_panes)
{
    QTemporaryDir dir;
    const QString a = dir.filePath(QStringLiteral("a.md"));
    const QString b = dir.filePath(QStringLiteral("b.md"));
    writeFile(a, "alpha\n");
    writeFile(b, "beta\n");
    QSettings().remove(QStringLiteral("session"));
    QSettings().remove(QStringLiteral("window"));
    {
        MainWindow window;
        window.resize(1200, 800);
        window.show();
        CHECK(window.openFile(a));
        action(window, QStringLiteral("Split Right"))->trigger();
        action(window, QStringLiteral("Split Right"))->trigger();
        CHECK(panes(window).size() == 3);

        // Three views of one file: an edit in any shows in all; one going leaves the other two linked.
        QList<EditorTab *> views = window.findChildren<EditorTab *>();
        CHECK(views.size() == 3);
        CHECK(views.size() == 3 && views[0]->twins().size() == 2);
        type(views[2]->editor(), 0, QStringLiteral("x"));
        for (EditorTab *view : views)
            CHECK(view->editor()->markdown() == QStringLiteral("xalpha\n"));
        views[1]->unlinkTwin();
        type(views[0]->editor(), 0, QStringLiteral("y"));
        CHECK(views[2]->editor()->markdown() == QStringLiteral("yxalpha\n"));
        CHECK(views[1]->editor()->markdown() == QStringLiteral("xalpha\n") && !views[1]->twin());
        views[1]->openTwin(views[1]); // a no-op
        views[0]->openTwin(views[1]); // back in the group, with the group's text
        CHECK(views[1]->editor()->markdown() == QStringLiteral("yxalpha\n") && views[1]->twins().size() == 2);

        // Split the middle pane down: it shares a nested splitter with the new pane.
        QList<QTabWidget *> list = panes(window);
        QTabWidget *middle = nullptr;
        for (QTabWidget *pane : list) {
            if (shown(pane) == views[1])
                middle = pane;
        }
        CHECK(middle != nullptr);
        middle->setCurrentWidget(views[1]);
        views[1]->setFocus();
        QApplication::processEvents();
        action(window, QStringLiteral("Split Down"))->trigger();
        CHECK(panes(window).size() == 4);
        auto *nested = qobject_cast<QSplitter *>(middle->parentWidget());
        CHECK(nested && nested->orientation() == Qt::Vertical && nested->count() == 2);
        CHECK(rootSplitter(window) && rootSplitter(window)->count() == 3);
        CHECK(window.openFile(b)); // in the new pane

        for (EditorTab *view : window.findChildren<EditorTab *>())
            view->editor()->document()->setModified(false);
        window.close(); // the session keeps all four panes
    }
    {
        MainWindow window;
        window.resize(1200, 800);
        window.show();
        window.restoreSession({});
        CHECK(panes(window).size() == 4);
        QSplitter *root = rootSplitter(window);
        CHECK(root && root->count() == 3 && root->orientation() == Qt::Horizontal);
        auto *nested = root ? qobject_cast<QSplitter *>(root->widget(1)) : nullptr;
        CHECK(nested && nested->orientation() == Qt::Vertical && nested->count() == 2);
        // a.md is in every pane (one group); b.md in the pane it was opened in.
        int aViews = 0, bViews = 0;
        for (EditorTab *view : window.findChildren<EditorTab *>()) {
            aViews += view->filePath() == a;
            bViews += view->filePath() == b;
        }
        CHECK(aViews == 4 && bViews == 1);
        for (EditorTab *view : window.findChildren<EditorTab *>()) {
            if (view->filePath() == a)
                CHECK(view->twins().size() == 3);
        }

        // Closing panes folds their splitters away.
        for (int round = 0; round < 3; ++round) {
            QTabWidget *last = panes(window).constLast();
            while (last->count() > 0)
                window.closeTab(qobject_cast<EditorTab *>(last->widget(0)));
            QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
        }
        CHECK(panes(window).size() == 1);
        root = rootSplitter(window);
        CHECK(root && root->count() == 1 && !qobject_cast<QSplitter *>(root->widget(0)));
        for (EditorTab *view : window.findChildren<EditorTab *>()) {
            CHECK(!view->twin());
            view->editor()->document()->setModified(false);
        }
        window.close();
    }
    QSettings().remove(QStringLiteral("session"));
}

TEST_CASE(sessions_from_two_pane_versions_still_open)
{
    QTemporaryDir dir;
    const QString a = dir.filePath(QStringLiteral("a.md"));
    const QString b = dir.filePath(QStringLiteral("b.md"));
    writeFile(a, "alpha\n");
    writeFile(b, "beta\n");
    QSettings settings;
    settings.remove(QStringLiteral("session"));
    settings.setValue(QStringLiteral("session/files"), QStringList{a});
    settings.setValue(QStringLiteral("session/files2"), QStringList{a, b});
    settings.setValue(QStringLiteral("session/pinned2"), QStringList{b});
    settings.setValue(QStringLiteral("session/splitVertical"), true);
    settings.setValue(QStringLiteral("session/current"), b);
    MainWindow window;
    window.show();
    window.restoreSession({});
    QList<QTabWidget *> list = panes(window);
    CHECK(list.size() == 2);
    QSplitter *root = rootSplitter(window);
    CHECK(root && root->orientation() == Qt::Vertical);
    if (list.size() == 2 && root) {
        list = {qobject_cast<QTabWidget *>(root->widget(0)), qobject_cast<QTabWidget *>(root->widget(1))};
        CHECK(list[0]->count() == 1 && list[1]->count() == 2);
        auto *second = qobject_cast<EditorTab *>(list[1]->widget(1));
        CHECK(second && second->filePath() == b && second->isPinned());
        CHECK(shown(list[1]) == second);
        CHECK(qobject_cast<EditorTab *>(list[0]->widget(0))->twin() == qobject_cast<EditorTab *>(list[1]->widget(0)));
    }
    for (EditorTab *view : window.findChildren<EditorTab *>())
        view->editor()->document()->setModified(false);
    window.close();
    settings.remove(QStringLiteral("session"));
}

TEST_CASE(tabs_move_between_several_panes)
{
    QTemporaryDir dir;
    const QString a = dir.filePath(QStringLiteral("a.md"));
    const QString b = dir.filePath(QStringLiteral("b.md"));
    writeFile(a, "alpha\n");
    writeFile(b, "[[a]]\n");
    QSettings().remove(QStringLiteral("session"));
    MainWindow window;
    window.resize(1200, 800);
    window.show();
    CHECK(window.openFile(b));
    action(window, QStringLiteral("Split Right"))->trigger();
    action(window, QStringLiteral("Split Right"))->trigger();
    QList<QTabWidget *> list = panes(window);
    CHECK(list.size() == 3);
    // A second view moved where the file already is: that view just goes.
    EditorTab *first = shown(list[0]);
    window.moveToPane(first, list[2]);
    QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
    CHECK(panes(window).size() == 2); // the first pane was left empty
    for (EditorTab *view : window.findChildren<EditorTab *>())
        view->editor()->document()->setModified(false);
    window.close();
    QSettings().remove(QStringLiteral("session"));
}

TEST_CASE(popout_windows)
{
    QTemporaryDir dir;
    const QString a = dir.filePath(QStringLiteral("a.md"));
    const QString b = dir.filePath(QStringLiteral("b.md"));
    writeFile(a, "alpha\n");
    writeFile(b, "beta\n");
    QSettings().remove(QStringLiteral("session"));
    QSettings().remove(QStringLiteral("window"));
    {
        MainWindow window;
        window.show();
        CHECK(window.openFile(a));
        CHECK(window.openFile(b));
        auto *tabB = window.findChildren<EditorTab *>().constLast();
        CHECK(tabB->filePath() == b);

        window.moveToNewWindow(tabB);
        CHECK(window.popouts().size() == 1);
        PopoutWindow *popout = window.popouts().value(0);
        CHECK(popout && popout->pane()->indexOf(tabB) == 0 && popout->isVisible());
        CHECK(popout && !popout->testAttribute(Qt::WA_QuitOnClose));
        CHECK(popout && popout->windowTitle().startsWith(QStringLiteral("b.md")));
        // The menu shortcuts work in there: Ctrl+W is among its actions.
        bool closeTab = false;
        for (QAction *action : popout->actions())
            closeTab = closeTab || QString(action->text()).remove(u'&') == QStringLiteral("Close Tab");
        CHECK(closeTab);

        // Another view of a in a second window: edits go both ways.
        EditorTab *tabA = nullptr;
        for (EditorTab *tab : window.findChildren<EditorTab *>()) {
            if (tab->filePath() == a)
                tabA = tab;
        }
        window.openInNewWindow(tabA);
        CHECK(window.popouts().size() == 2);
        EditorTab *copy = tabA->twin();
        CHECK(copy && copy->window() != &window && copy->window() != popout);
        type(copy->editor(), 0, QStringLiteral("x"));
        CHECK(tabA->editor()->markdown() == QStringLiteral("xalpha\n"));
        tabA->editor()->document()->setModified(false);
        for (EditorTab *tab : tabA->twins())
            tab->editor()->document()->setModified(false);
        window.close(); // the session keeps the pop-outs
        CHECK(!popout->isVisible());
    }
    {
        MainWindow window;
        window.show();
        window.restoreSession({});
        CHECK(window.popouts().size() == 2);
        int bInPopout = 0;
        for (PopoutWindow *popout : window.popouts()) {
            for (int i = 0; i < popout->pane()->count(); ++i)
                bInPopout += qobject_cast<EditorTab *>(popout->pane()->widget(i))->filePath() == b;
        }
        CHECK(bInPopout == 1);

        // Closing a pop-out closes its tabs and the window; the main window keeps its pane.
        PopoutWindow *first = window.popouts().value(0);
        const QPointer<PopoutWindow> guard(first);
        first->close(); // asks the main window, queued
        QCoreApplication::processEvents();
        QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
        CHECK(!guard && window.popouts().size() == 1);
        CHECK(!panes(window).isEmpty());
        for (EditorTab *tab : window.findChildren<EditorTab *>())
            tab->editor()->document()->setModified(false);
        window.close();
    }
    QSettings().remove(QStringLiteral("session"));
}
