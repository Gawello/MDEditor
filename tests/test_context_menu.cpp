#include "TestHarness.h"
#include "app/Bookmarks.h"
#include "app/EditorTab.h"
#include "app/FileActions.h"
#include "app/Hotkeys.h"
#include "app/MainWindow.h"
#include "app/Translation.h"
#include "document/Document.h"
#include "editor/MarkdownEditor.h"
#include "panels/FolderPanel.h"
#include "panels/SearchPanel.h"

#include <QAction>
#include <QDir>
#include <QApplication>
#include <QFile>
#include <QKeyEvent>
#include <QListWidget>
#include <QMap>
#include <QMenuBar>
#include <QMenu>
#include <QScopeGuard>
#include <QSettings>
#include <QTemporaryDir>
#include <QTextBlock>
#include <QTextLayout>
#include <QToolButton>

#include <iostream>
#include <memory>

namespace {

QString plain(QString text)
{
    text = text.section(u'\t', 0, 0);
    return text.remove(u'&');
}

QAction *findAction(QMenu *menu, const QString &text)
{
    for (QAction *action : menu->actions()) {
        if (plain(action->text()) == text)
            return action;
    }
    return nullptr;
}

QMenu *findMenu(QMenu *menu, const QString &text)
{
    QAction *action = findAction(menu, text);
    return action ? action->menu() : nullptr;
}

void putCursor(MarkdownEditor &editor, int block, int column)
{
    QTextCursor cursor(editor.document()->findBlockByNumber(block));
    cursor.setPosition(cursor.position() + column);
    editor.setTextCursor(cursor);
}

void writeFile(const QString &path, const QByteArray &data)
{
    QFile file(path);
    CHECK(file.open(QIODevice::WriteOnly));
    file.write(data);
}

const QString table = QStringLiteral("| a | b |\n| --- | --- |\n| 1 | 2 |\n| 3 | 4 |");

} // namespace

TEST_CASE(context_menu_offers_markdown_commands)
{
    MarkdownEditor editor;
    editor.setMarkdown(QStringLiteral("text\n\n") + table);
    putCursor(editor, 0, 1);
    std::unique_ptr<QMenu> menu = editor.createContextMenu(editor.cursorRect().center());
    CHECK(findMenu(menu.get(), QStringLiteral("Format")));
    CHECK(findMenu(menu.get(), QStringLiteral("Paragraph")));
    CHECK(findMenu(menu.get(), QStringLiteral("Insert")));
    CHECK(findAction(menu.get(), QStringLiteral("Add Link")));
    CHECK(!findMenu(menu.get(), QStringLiteral("Table"))); // not in a table

    putCursor(editor, 4, 3);
    menu = editor.createContextMenu(editor.cursorRect().center());
    QMenu *tableMenu = findMenu(menu.get(), QStringLiteral("Table"));
    CHECK(tableMenu);
    if (tableMenu) {
        CHECK(findAction(tableMenu, QStringLiteral("Delete Row"))->isEnabled());
        CHECK(!findAction(tableMenu, QStringLiteral("Move Column Left"))->isEnabled()); // first column
    }
}

TEST_CASE(context_menu_paragraph_checks_current_style)
{
    MarkdownEditor editor;
    editor.setMarkdown(QStringLiteral("> ## quoted heading"));
    std::unique_ptr<QMenu> menu = editor.createContextMenu(editor.cursorRect().center());
    QMenu *paragraph = findMenu(menu.get(), QStringLiteral("Paragraph"));
    CHECK(paragraph);
    if (!paragraph)
        return;
    emit paragraph->aboutToShow();
    CHECK(findAction(paragraph, QStringLiteral("Heading 2"))->isChecked());
    CHECK(findAction(paragraph, QStringLiteral("Quote"))->isChecked());
    CHECK(!findAction(paragraph, QStringLiteral("Heading 1"))->isChecked());

    findAction(paragraph, QStringLiteral("Bullet List"))->trigger();
    CHECK(editor.markdown() == QStringLiteral("> - quoted heading"));
}

TEST_CASE(table_actions_edit_rows_and_columns)
{
    MarkdownEditor editor;
    editor.setMarkdown(table);
    putCursor(editor, 2, 2); // "1"

    CHECK(editor.tableAction(MarkdownEditor::TableAction::RowBelow));
    CHECK(editor.textCursor().blockNumber() == 3); // in the new row
    CHECK(editor.document()->blockCount() == 5);

    putCursor(editor, 4, 7); // "4"
    CHECK(editor.tableAction(MarkdownEditor::TableAction::MoveRowUp));
    CHECK(editor.textCursor().blockNumber() == 3);
    CHECK(editor.document()->findBlockByNumber(3).text().contains(u'4'));

    CHECK(editor.tableAction(MarkdownEditor::TableAction::DeleteColumn)); // column b
    CHECK(!editor.markdown().contains(u'b'));
    CHECK(editor.markdown().contains(u'a'));

    editor.document()->undo(); // one undo step per action
    CHECK(editor.markdown().contains(u'b'));

    putCursor(editor, 0, 2);
    CHECK(!editor.tableAction(MarkdownEditor::TableAction::DeleteRow)); // the header stays
    CHECK(editor.tableAction(MarkdownEditor::TableAction::DeleteTable));
    CHECK(editor.markdown().isEmpty());
}

TEST_CASE(line_style_keeps_the_caret_in_its_text)
{
    MarkdownEditor editor;
    editor.setMarkdown(QStringLiteral("- item"));
    putCursor(editor, 0, 4); // before "em"
    editor.setLineStyle(md::LineStyle::Heading, 1);
    CHECK(editor.markdown() == QStringLiteral("# item"));
    CHECK(editor.textCursor().positionInBlock() == 4);
}

TEST_CASE(links_and_footnotes)
{
    MarkdownEditor editor;
    editor.setMarkdown(QStringLiteral("see docs"));
    QTextCursor cursor = editor.textCursor();
    cursor.setPosition(4);
    cursor.setPosition(8, QTextCursor::KeepAnchor);
    editor.setTextCursor(cursor);
    editor.insertLink(false);
    CHECK(editor.markdown() == QStringLiteral("see [docs]()"));
    CHECK(editor.textCursor().position() == 11); // between the parentheses

    editor.setMarkdown(QStringLiteral("a[^1] b\n\n[^1]: one"));
    putCursor(editor, 0, 7);
    editor.insertSnippet(MarkdownEditor::Snippet::Footnote);
    CHECK(editor.markdown() == QStringLiteral("a[^1] b[^2]\n\n[^1]: one\n[^2]: "));
    CHECK(editor.textCursor().atEnd());
}

TEST_CASE(plain_text_mode_shows_text_as_is)
{
    MarkdownEditor editor;
    editor.setMarkdown(QStringLiteral("# not a heading\n**x**"));
    CHECK(!editor.document()->firstBlock().layout()->formats().isEmpty());
    editor.setMarkdownMode(false);
    CHECK(!editor.document()->isModified());
    for (QTextBlock b = editor.document()->firstBlock(); b.isValid(); b = b.next())
        CHECK(b.layout()->formats().isEmpty() && !b.userData());

    std::unique_ptr<QMenu> menu = editor.createContextMenu(QPoint(5, 5));
    CHECK(!findMenu(menu.get(), QStringLiteral("Format")));
    CHECK(findAction(menu.get(), QStringLiteral("Undo")));

    editor.setMarkdownMode(true);
    CHECK(!editor.document()->firstBlock().next().layout()->formats().isEmpty());
}

TEST_CASE(tabs_pick_the_mode_from_the_file_type)
{
    QTemporaryDir dir;
    const QString script = dir.filePath(QStringLiteral("tool.py"));
    const QString note = dir.filePath(QStringLiteral("note.md"));
    writeFile(script, "# comment\nprint(1)\n");
    writeFile(note, "# Title\n");

    EditorTab tab;
    QString error;
    CHECK(tab.load(script, error));
    CHECK(!tab.editor()->markdownMode());
    CHECK(tab.load(note, error));
    CHECK(tab.editor()->markdownMode());

    tab.setFilePath(dir.filePath(QStringLiteral("note.txt"))); // renamed elsewhere in the app
    CHECK(!tab.editor()->markdownMode());
    CHECK(!tab.isModified());
}

TEST_CASE(binary_files_are_not_loaded)
{
    QTemporaryDir dir;
    const QString image = dir.filePath(QStringLiteral("image.png"));
    writeFile(image, QByteArray("\x89PNG\r\n\x1a\n\0\0\0\rIHDR", 16));
    const LoadedFile file = Document::read(image);
    CHECK(!file.ok);
    CHECK(file.binary);

    EditorTab tab;
    QString error;
    bool binary = false;
    CHECK(!tab.load(image, error, &binary));
    CHECK(binary);
}

TEST_CASE(file_actions_rename_copy_and_create)
{
    QTemporaryDir dir;
    const QString note = dir.filePath(QStringLiteral("a.md"));
    writeFile(note, "x");

    const FileActions::Result copy = FileActions::duplicate(note, nullptr);
    CHECK(copy.ok);
    CHECK(copy.path == dir.filePath(QStringLiteral("a 1.md")));
    CHECK(FileActions::duplicate(note, nullptr).path == dir.filePath(QStringLiteral("a 2.md")));

    CHECK(!FileActions::rename(note, copy.path, nullptr).ok); // never replaces another file
    const FileActions::Result renamed = FileActions::rename(note, dir.filePath(QStringLiteral("b.md")), nullptr);
    CHECK(renamed.ok);
    CHECK(QFile::exists(dir.filePath(QStringLiteral("b.md"))));

    CHECK(FileActions::createFile(dir.filePath(QStringLiteral("c.md")), nullptr).ok);
    CHECK(!FileActions::createFile(dir.filePath(QStringLiteral("c.md")), nullptr).ok);
    CHECK(FileActions::createFolder(dir.filePath(QStringLiteral("sub")), nullptr).ok);

    CHECK(FileActions::isSameOrInside(dir.filePath(QStringLiteral("sub/x.md")), dir.filePath(QStringLiteral("sub"))));
    CHECK(!FileActions::isSameOrInside(dir.filePath(QStringLiteral("subway.md")), dir.filePath(QStringLiteral("sub"))));
    CHECK(!FileActions::checkName(QStringLiteral("a/b")).isEmpty());
    CHECK(FileActions::checkName(QStringLiteral("notes 2024")).isEmpty());
}

// QPlainTextEdit takes Ctrl+K (delete to end of line on X11) before the window's Add External Link.
TEST_CASE(ctrl_k_is_left_to_the_window_in_markdown)
{
    MarkdownEditor editor;
    QKeyEvent override(QEvent::ShortcutOverride, Qt::Key_K, Qt::ControlModifier);
    QApplication::sendEvent(&editor, &override);
    CHECK(!override.isAccepted());
}

TEST_CASE(bookmarks_follow_moves_and_deletes)
{
    // Absolute paths on every system ("/notes" would become "C:/notes" on Windows).
    const QString base = QDir::cleanPath(QDir::temp().absoluteFilePath(QStringLiteral("notes")));
    const auto at = [&](const QString &relative) { return base + u'/' + relative; };
    Bookmarks::setOrder({});
    Bookmarks::add(at(QStringLiteral("a.md")));
    Bookmarks::add(at(QStringLiteral("sub")));
    Bookmarks::add(at(QStringLiteral("sub/b.md")));
    Bookmarks::add(at(QStringLiteral("a.md"))); // once only
    CHECK(Bookmarks::list().size() == 3);

    Bookmarks::moved(at(QStringLiteral("sub")), at(QStringLiteral("other")));
    CHECK(Bookmarks::list()
          == (QStringList{at(QStringLiteral("a.md")), at(QStringLiteral("other")), at(QStringLiteral("other/b.md"))}));
    Bookmarks::removed(at(QStringLiteral("other")));
    CHECK(Bookmarks::list() == QStringList{at(QStringLiteral("a.md"))});
    Bookmarks::toggle(at(QStringLiteral("a.md")));
    CHECK(Bookmarks::list().isEmpty());
}

TEST_CASE(bookmarks_of_headings_and_searches)
{
    const QString base = QDir::cleanPath(QDir::temp().absoluteFilePath(QStringLiteral("notes")));
    const QString note = base + QStringLiteral("/sub/a.md");
    Bookmarks::setOrder({});
    const QString heading = Bookmarks::headingKey(note, QStringLiteral("Plan # 2"));
    const QString search = Bookmarks::searchKey(QStringLiteral("tag:#x OR \"y z\""));
    Bookmarks::add(note);
    Bookmarks::add(heading);
    Bookmarks::add(search);
    Bookmarks::add(heading); // once only
    CHECK(Bookmarks::list() == (QStringList{note, heading, search}));

    const Bookmarks::Entry entry = Bookmarks::parse(heading);
    CHECK(entry.kind == Bookmarks::Kind::Heading && entry.path == note && entry.heading == QStringLiteral("Plan # 2"));
    CHECK(Bookmarks::title(entry) == QStringLiteral("a › Plan # 2"));
    CHECK(Bookmarks::parse(search).kind == Bookmarks::Kind::Search);
    CHECK(Bookmarks::parse(search).query == QStringLiteral("tag:#x OR \"y z\""));
    CHECK(Bookmarks::parse(note).kind == Bookmarks::Kind::Path);
    // The file and its heading are separate bookmarks.
    Bookmarks::remove(note);
    CHECK(Bookmarks::contains(heading) && !Bookmarks::contains(note));

    // A heading follows its note; a search has no file to follow.
    Bookmarks::moved(base + QStringLiteral("/sub"), base + QStringLiteral("/other"));
    const QString moved = Bookmarks::headingKey(base + QStringLiteral("/other/a.md"), QStringLiteral("Plan # 2"));
    CHECK(Bookmarks::list() == (QStringList{moved, search}));
    Bookmarks::removed(base + QStringLiteral("/other/a.md"));
    CHECK(Bookmarks::list() == QStringList{search});
    Bookmarks::toggle(search);
    CHECK(Bookmarks::list().isEmpty());
}

TEST_CASE(bookmarks_of_headings_and_searches_from_the_window)
{
    QTemporaryDir dir;
    const QString a = dir.filePath(QStringLiteral("a.md"));
    const QString b = dir.filePath(QStringLiteral("b.md"));
    writeFile(a, "# Top\n\nintro\n\n## Second part\n\ntext here\nmore\n");
    writeFile(b, "# B\n");
    Bookmarks::setOrder({});
    QSettings().remove(QStringLiteral("session"));
    QSettings().remove(QStringLiteral("window"));
    MainWindow window;
    window.show();
    CHECK(window.openFile(a));
    const auto action = [&](const QString &text) {
        for (QAction *candidate : window.findChildren<QAction *>()) {
            if (plain(candidate->text()) == text)
                return candidate;
        }
        return static_cast<QAction *>(nullptr);
    };
    const auto current = [&] {
        for (EditorTab *tab : window.findChildren<EditorTab *>()) {
            if (tab->isVisible())
                return tab;
        }
        return static_cast<EditorTab *>(nullptr);
    };
    putCursor(*current()->editor(), 6, 2); // "text here"
    action(QStringLiteral("Bookmark Heading Under Cursor"))->trigger();
    CHECK(Bookmarks::list() == QStringList{Bookmarks::headingKey(a, QStringLiteral("Second part"))});
    putCursor(*current()->editor(), 0, 0);
    action(QStringLiteral("Bookmark Heading Under Cursor"))->trigger();
    CHECK(Bookmarks::list().size() == 2);

    // The search panel's star bookmarks the query as typed.
    auto *search = window.findChild<SearchPanel *>();
    search->focusSearch(QStringLiteral("text"));
    auto *star = search->findChild<QToolButton *>(QStringLiteral("bookmarkSearch"));
    CHECK(star && star->isEnabled() && star->text() == QStringLiteral("☆"));
    star->click();
    CHECK(Bookmarks::contains(Bookmarks::searchKey(QStringLiteral("text"))) && star->text() == QStringLiteral("★"));

    // Clicking them in the folder panel: the note at the heading, the search run again.
    CHECK(window.openFile(b));
    auto *list = window.findChild<FolderPanel *>()->findChild<QListWidget *>();
    CHECK(list && list->count() == 3);
    CHECK(list->item(0)->text() == QStringLiteral("a › Second part"));
    CHECK(list->item(2)->text() == QStringLiteral("Search: text"));
    emit list->itemClicked(list->item(0));
    CHECK(current()->filePath() == a && current()->editor()->textCursor().blockNumber() == 4);
    search->focusSearch(QStringLiteral("other"));
    emit list->itemClicked(list->item(2));
    CHECK(search->text() == QStringLiteral("text"));

    // A heading bookmark of a deleted note opens nothing (following a link would create it).
    const QString gone = dir.filePath(QStringLiteral("gone.md"));
    Bookmarks::add(Bookmarks::headingKey(gone, QStringLiteral("X")));
    emit list->itemClicked(list->item(3));
    CHECK(!QFile::exists(gone));
    Bookmarks::setOrder({});
    for (EditorTab *tab : window.findChildren<EditorTab *>())
        tab->editor()->document()->setModified(false);
    window.close();
}

TEST_CASE(file_actions_move_into_another_folder)
{
    QTemporaryDir dir;
    QDir(dir.path()).mkdir(QStringLiteral("sub"));
    const QString note = dir.filePath(QStringLiteral("a.md"));
    writeFile(note, "x");
    const FileActions::Result moved = FileActions::move(note, dir.filePath(QStringLiteral("sub/a.md")), nullptr);
    CHECK(moved.ok);
    CHECK(!QFile::exists(note) && QFile::exists(dir.filePath(QStringLiteral("sub/a.md"))));
    writeFile(note, "y");
    CHECK(!FileActions::move(note, dir.filePath(QStringLiteral("sub/a.md")), nullptr).ok); // never replaces
}

namespace {

// The mnemonic letter of a menu entry ("Paste as Plain T&ext" -> 'e'), 0 if none. "&&" is a literal '&'.
QChar mnemonic(const QString &text)
{
    for (int i = 0; i + 1 < text.size(); ++i) {
        if (text[i] != u'&')
            continue;
        if (text[i + 1] == u'&') {
            ++i;
            continue;
        }
        return text[i + 1].toLower();
    }
    return {};
}

void checkMnemonics(QMenu *menu)
{
    QMap<QChar, QString> seen;
    for (QAction *action : menu->actions()) {
        const QChar key = mnemonic(action->text().section(u'\t', 0, 0));
        if (!key.isNull()) {
            if (seen.contains(key))
                std::cerr << "  duplicate &" << QString(key).toStdString() << ": " << seen[key].toStdString() << " / "
                          << action->text().toStdString() << "\n";
            CHECK(!seen.contains(key));
            seen.insert(key, action->text());
        }
        if (action->menu())
            checkMnemonics(action->menu());
    }
}

} // namespace

TEST_CASE(context_menu_mnemonics_are_unique)
{
    MarkdownEditor editor;
    editor.setMarkdown(QStringLiteral("[link](http://x)\n\n") + table);
    putCursor(editor, 4, 2);
    std::unique_ptr<QMenu> inTable = editor.createContextMenu(editor.cursorRect().center());
    checkMnemonics(inTable.get());
    putCursor(editor, 0, 2);
    std::unique_ptr<QMenu> onLink = editor.createContextMenu(editor.cursorRect().center());
    checkMnemonics(onLink.get());

    // A link to an existing note adds the file's entries.
    QTemporaryDir dir;
    QFile note(dir.filePath(QStringLiteral("Other.md")));
    CHECK(note.open(QIODevice::WriteOnly));
    note.close();
    MarkdownEditor withNote;
    withNote.setDocumentPath(dir.filePath(QStringLiteral("Here.md")));
    withNote.setMarkdown(QStringLiteral("[[Other]] and text"));
    putCursor(withNote, 0, 3);
    std::unique_ptr<QMenu> onNote = withNote.createContextMenu(withNote.cursorRect().center());
    CHECK(onNote->actions().size() > onLink->actions().size());
    checkMnemonics(onNote.get());
}

// F2 is the window's Rename; the editor must not keep it.
TEST_CASE(f2_is_left_to_the_window)
{
    MarkdownEditor editor;
    QKeyEvent override(QEvent::ShortcutOverride, Qt::Key_F2, Qt::NoModifier);
    QApplication::sendEvent(&editor, &override);
    CHECK(!override.isAccepted());
}

TEST_CASE(main_menu_mnemonics_are_unique)
{
    MainWindow window;
    QMap<QChar, QString> menus;
    for (QAction *action : window.menuBar()->actions()) {
        const QChar key = mnemonic(action->text());
        CHECK(!key.isNull() && !menus.contains(key));
        menus.insert(key, action->text());
        if (action->menu())
            checkMnemonics(action->menu());
    }
}

// The Polish interface: every menu command translated, mnemonics unique, hotkey ids the English ones.
TEST_CASE(polish_interface)
{
    QMap<QString, QString> english; // id -> name
    {
        MainWindow window;
        for (const Hotkeys::Entry &entry : Hotkeys::instance().entries())
            english.insert(entry.id, entry.name);
    }
    Translation::install(*qApp, QStringLiteral("pl"));
    const auto restore = qScopeGuard([] { Translation::install(*qApp, QStringLiteral("en")); });
    CHECK(QCoreApplication::translate("MainWindow", "%n word(s)", nullptr, 1) == QStringLiteral("1 słowo"));
    CHECK(QCoreApplication::translate("MainWindow", "%n word(s)", nullptr, 3) == QStringLiteral("3 słowa"));
    CHECK(QCoreApplication::translate("MainWindow", "%n word(s)", nullptr, 25) == QStringLiteral("25 słów"));

    MainWindow window;
    QMap<QString, QString> polish;
    for (const Hotkeys::Entry &entry : Hotkeys::instance().entries())
        polish.insert(entry.id, entry.name);
    CHECK(polish.keys() == english.keys());
    for (auto it = english.cbegin(); it != english.cend(); ++it) {
        if (polish.value(it.key()) == it.value() && !it.value().contains(QStringLiteral("UTF")))
            std::cerr << "  untranslated: " << it.key().toStdString() << "\n";
    }
    for (auto it = english.cbegin(); it != english.cend(); ++it)
        CHECK(polish.value(it.key()) != it.value() || it.value().contains(QStringLiteral("UTF")));

    QMap<QChar, QString> menus;
    for (QAction *action : window.menuBar()->actions()) {
        const QChar key = mnemonic(action->text());
        CHECK(!key.isNull() && !menus.contains(key));
        menus.insert(key, action->text());
        if (action->menu())
            checkMnemonics(action->menu());
    }

    MarkdownEditor editor;
    editor.setMarkdown(QStringLiteral("[link](http://x)\n\n") + table);
    putCursor(editor, 4, 2);
    std::unique_ptr<QMenu> inTable = editor.createContextMenu(editor.cursorRect().center());
    checkMnemonics(inTable.get());
    putCursor(editor, 0, 2);
    std::unique_ptr<QMenu> onLink = editor.createContextMenu(editor.cursorRect().center());
    checkMnemonics(onLink.get());
    CHECK(onLink->actions().constFirst()->text().contains(QStringLiteral("Otwórz")));
}

TEST_CASE(callout_type_from_the_menu)
{
    MarkdownEditor editor;
    editor.setMarkdown(QStringLiteral("> [!note]- Title\n> body\n\nafter"));
    editor.setTextCursor(QTextCursor(editor.document()->findBlockByNumber(1)));
    editor.setCalloutType(0, QStringLiteral("warning"));
    CHECK(editor.markdown() == QStringLiteral("> [!warning]- Title\n> body\n\nafter"));
    editor.undo();
    CHECK(editor.markdown() == QStringLiteral("> [!note]- Title\n> body\n\nafter"));
    editor.setCalloutType(3, QStringLiteral("tip")); // not a callout
    CHECK(editor.markdown() == QStringLiteral("> [!note]- Title\n> body\n\nafter"));
}

TEST_CASE(delete_footnote_from_the_context_menu)
{
    MarkdownEditor editor;
    editor.resize(500, 300);
    const QString text = QStringLiteral("Text[^a] here.\n\n[^a]: The note.\n");
    editor.setMarkdown(text);
    editor.setTextCursor(QTextCursor(editor.document()->lastBlock()));
    // On the reference: the menu offers to delete it.
    QTextCursor on(editor.document()->firstBlock());
    on.setPosition(6);
    const QPoint pos = editor.cursorRect(on).center();
    std::unique_ptr<QMenu> menu = editor.createContextMenu(pos);
    QAction *remove = nullptr;
    for (QAction *a : menu->actions()) {
        if (QString(a->text()).remove(u'&') == QStringLiteral("Delete Footnote and References"))
            remove = a;
    }
    CHECK(remove != nullptr);
    if (remove)
        remove->trigger();
    CHECK(editor.markdown() == QStringLiteral("Text here.\n\n"));
    editor.document()->undo();
    CHECK(editor.markdown() == text);
    // Elsewhere: not offered.
    menu = editor.createContextMenu(editor.cursorRect(QTextCursor(editor.document()->firstBlock())).center());
    bool offered = false;
    for (QAction *a : menu->actions())
        offered = offered || QString(a->text()).remove(u'&') == QStringLiteral("Delete Footnote and References");
    CHECK(!offered);
}
