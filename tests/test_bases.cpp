#include "TestHarness.h"
#include "notes/NoteIndex.h"
#include "app/EditorTab.h"
#include "app/MainWindow.h"
#include "bases/BaseView.h"
#include "editor/MarkdownEditor.h"

#include <QAbstractTextDocumentLayout>
#include <QAction>
#include <QApplication>
#include <QDir>
#include <QElapsedTimer>
#include <QFile>
#include <QHeaderView>
#include <QSettings>
#include <QTableWidget>
#include <QTemporaryDir>
#include <QThread>

namespace {

void writeFile(const QString &path, const QByteArray &data)
{
    QDir().mkpath(QFileInfo(path).absolutePath());
    QFile file(path);
    CHECK(file.open(QIODevice::WriteOnly));
    file.write(data);
}

QByteArray readFile(const QString &path)
{
    QFile file(path);
    return file.open(QIODevice::ReadOnly) ? file.readAll() : QByteArray();
}

bool waitFor(const std::function<bool()> &done, int milliseconds = 5000)
{
    QElapsedTimer timer;
    timer.start();
    while (!done() && timer.elapsed() < milliseconds) {
        QApplication::processEvents();
        QThread::msleep(5);
    }
    return done();
}

QAction *action(MainWindow &window, const QString &text)
{
    for (QAction *candidate : window.findChildren<QAction *>()) {
        if (QString(candidate->text()).remove(u'&') == text)
            return candidate;
    }
    return nullptr;
}

QStringList column(QTableWidget *table, int c)
{
    QStringList out;
    for (int r = 0; r < table->rowCount(); ++r)
        out << (table->item(r, c) ? table->item(r, c)->text() : QString());
    return out;
}

} // namespace

TEST_CASE(bases_show_and_edit_the_folder)
{
    QTemporaryDir dir;
    writeFile(dir.filePath(QStringLiteral("books/Dune.md")), "---\ntags: [book]\nrating: 5\nread: true\n---\nDune\n");
    writeFile(dir.filePath(QStringLiteral("books/Emma.md")), "---\ntags: [book]\nrating: 3\nread: false\n---\nEmma\n");
    writeFile(dir.filePath(QStringLiteral("notes/Idea.md")), "---\nstatus: draft\n---\n");
    const QString basePath = dir.filePath(QStringLiteral("Books.base"));
    writeFile(basePath, "filters:\n  and:\n    - file.hasTag(\"book\")\nformulas:\n  double: rating * 2\n"
                        "views:\n  - type: table\n    name: All\n    order:\n      - file.name\n      - rating\n      - read\n"
                        "      - formula.double\n");
    QSettings().remove(QStringLiteral("session"));
    QSettings().remove(QStringLiteral("window"));
    MainWindow window;
    window.resize(1100, 700);
    window.show();
    window.openFolder(dir.path());
    CHECK(window.openFile(basePath));
    EditorTab *tab = nullptr;
    for (EditorTab *candidate : window.findChildren<EditorTab *>())
        tab = candidate->filePath() == QFileInfo(basePath).absoluteFilePath() ? candidate : tab;
    CHECK(tab && tab->baseView());
    if (!tab || !tab->baseView())
        return;
    BaseView *base = tab->baseView();
    CHECK(base->isVisible() && !tab->editor()->isVisible());
    CHECK(waitFor([&] { return base->hasContext() && base->result().total == 2; }));
    QTableWidget *table = base->table();
    CHECK(column(table, 0) == (QStringList{QStringLiteral("Dune"), QStringLiteral("Emma")}));
    CHECK(column(table, 3) == (QStringList{QStringLiteral("10"), QStringLiteral("6")}));
    CHECK(table->item(0, 2)->checkState() == Qt::Checked);

    // A click on a column sorts by it (written into the file, as Obsidian does); again: the other way.
    emit table->horizontalHeader()->sectionClicked(1);
    CHECK(tab->editor()->markdown().contains(QStringLiteral("sort:\n      - property: rating\n        direction: ASC")));
    CHECK(column(table, 0).first() == QStringLiteral("Emma"));
    emit table->horizontalHeader()->sectionClicked(1);
    CHECK(column(table, 0).first() == QStringLiteral("Dune"));
    CHECK(tab->isModified());

    // Editing a cell changes the note's property, keeping the rest of the note.
    table->item(1, 1)->setText(QStringLiteral("4"));
    CHECK(waitFor([&] { return readFile(dir.filePath(QStringLiteral("books/Emma.md"))).contains("rating: 4"); }));
    CHECK(readFile(dir.filePath(QStringLiteral("books/Emma.md"))) == "---\ntags: [book]\nrating: 4\nread: false\n---\nEmma\n");
    table->item(1, 2)->setCheckState(Qt::Checked);
    CHECK(waitFor([&] { return readFile(dir.filePath(QStringLiteral("books/Emma.md"))).contains("read: true"); }));
    CHECK(waitFor([&] { return base->result().total == 2 && column(base->table(), 3).contains(QStringLiteral("8")); }));

    // Columns, summaries, groups and views go into the file too.
    base->setSummary(QStringLiteral("note.rating"), QStringLiteral("Average"));
    CHECK(base->result().summaries[1] == u"4.5");
    base->setGroupBy(QStringLiteral("note.read"));
    CHECK(base->result().groups.size() == 1); // both read now
    base->setColumns({QStringLiteral("file.basename"), QStringLiteral("note.rating")});
    CHECK(base->result().columns.size() == 2);
    base->addView(QStringLiteral("cards"));
    CHECK(base->currentView() == 1);
    CHECK(base->result().type == u"cards");
    CHECK(tab->editor()->markdown().contains(QStringLiteral("  - type: cards\n    name: Cards")));
    base->setCurrentView(0);
    CHECK(base->result().name == u"All");

    // Undo goes through the text, as for canvases.
    action(window, QStringLiteral("Undo"))->trigger();
    CHECK(base->result().type == u"table");

    // A new base: Obsidian's default, a table of everything.
    action(window, QStringLiteral("Save"))->trigger();
    window.close();
}

TEST_CASE(bases_without_a_folder_or_with_broken_yaml)
{
    BaseView view;
    CHECK(view.setSource(QStringLiteral("views:\n  - type: table\n    name: T\n")));
    CHECK(!view.hasContext());
    QString error;
    CHECK(!view.setSource(QStringLiteral("a: 1\na: 2\n"), &error));
    CHECK(error.contains(QStringLiteral("duplicate")));
    CHECK(!view.setSource(QStringLiteral("- just\n- a list\n"), &error));
    // An empty file is an empty base: a table of everything once there are files.
    CHECK(view.setSource(QString()));
    auto context = std::make_shared<bases::Context>();
    bases::File f;
    f.path = u"a.md";
    f.name = u"a.md";
    f.basename = u"a";
    f.ext = u"md";
    context->files.push_back(f);
    view.setContext(context, QDir::tempPath());
    CHECK(view.result().total == 1);
    CHECK(view.table()->rowCount() == 1);
}

#include "editor/LivePreviewHighlighter.h"

#include <QTextBlock>
#include <QTextCursor>

TEST_CASE(base_blocks_are_drawn_in_notes)
{
    QTemporaryDir dir;
    writeFile(dir.filePath(QStringLiteral("Dune.md")), "---\ntags: [book]\n---\n");
    writeFile(dir.filePath(QStringLiteral("Emma.md")), "---\ntags: [book]\n---\nSee [[Shelf]]\n");
    const QString shelf = dir.filePath(QStringLiteral("Shelf.md"));
    writeFile(shelf, "# Shelf\n\n```base\nfilters:\n  and:\n    - file.hasTag(\"book\")\nviews:\n  - type: table\n    name: Books\n```\n\n"
                     "```base\nfilters:\n  and:\n    - file.hasLink(this.file)\n```\n\nend\n");
    QSettings().remove(QStringLiteral("session"));
    MainWindow window;
    window.resize(900, 700);
    window.show();
    window.openFolder(dir.path());
    CHECK(window.openFile(shelf));
    EditorTab *tab = nullptr;
    for (EditorTab *candidate : window.findChildren<EditorTab *>())
        tab = candidate->filePath() == QFileInfo(shelf).absoluteFilePath() ? candidate : tab;
    CHECK(tab != nullptr);
    if (!tab)
        return;
    MarkdownEditor *editor = tab->editor();
    editor->setTextCursor(QTextCursor(editor->document()->lastBlock()));
    const auto shown = [&](int block) {
        const auto *data = static_cast<const BlockData *>(editor->document()->findBlockByNumber(block).userData());
        return data && data->diagramShown;
    };
    CHECK(waitFor([&] { return shown(2) && shown(11); }));
    // The cursor in a block shows its YAML.
    editor->setTextCursor(QTextCursor(editor->document()->findBlockByNumber(4)));
    CHECK(!shown(2));
    CHECK(shown(11));
}

TEST_CASE(query_blocks_show_search_results)
{
    QTemporaryDir dir;
    writeFile(dir.filePath(QStringLiteral("a.md")), "An apple a day\n");
    writeFile(dir.filePath(QStringLiteral("b.md")), "Apples and pears\n#fruit\n");
    writeFile(dir.filePath(QStringLiteral("c.md")), "Nothing here\n");
    const QString note = dir.filePath(QStringLiteral("Search.md"));
    writeFile(note, "# Search\n\n```query\napple\n```\n\n```query\ntag:#fruit\n```\n\nend\n");
    QSettings().remove(QStringLiteral("session"));
    MainWindow window;
    window.resize(900, 700);
    window.show();
    window.openFolder(dir.path());
    CHECK(window.openFile(note));
    EditorTab *tab = nullptr;
    for (EditorTab *candidate : window.findChildren<EditorTab *>())
        tab = candidate->filePath() == QFileInfo(note).absoluteFilePath() ? candidate : tab;
    CHECK(tab != nullptr);
    if (!tab)
        return;
    MarkdownEditor *editor = tab->editor();
    editor->setTextCursor(QTextCursor(editor->document()->lastBlock()));
    const auto shown = [&](int block) {
        const auto *data = static_cast<const BlockData *>(editor->document()->findBlockByNumber(block).userData());
        return data && data->diagramShown;
    };
    CHECK(waitFor([&] { return shown(2) && shown(6); }));
    // The drawing is as tall as its results: two files for "apple" (the note itself mentions it too).
    const auto height = [&](int block) {
        return editor->document()->documentLayout()->blockBoundingRect(editor->document()->findBlockByNumber(block)).height();
    };
    const qreal one = height(6);
    const qreal two = height(2);
    CHECK(two > one);

    // A new note mentioning it: the block searches again and grows.
    const QString more = dir.filePath(QStringLiteral("d.md"));
    writeFile(more, "apple crumble\n");
    auto *index = window.findChild<NoteIndex *>();
    CHECK(index != nullptr);
    if (index)
        index->update(more, QStringLiteral("apple crumble\n"));
    CHECK(waitFor([&] { return height(2) > two; }));
}

#include <QTextBlock>
#include <QTextBrowser>
#include <QTextList>

TEST_CASE(base_list_view_like_obsidian)
{
    QTemporaryDir dir;
    writeFile(dir.filePath(QStringLiteral("Dune.md")), "---\nauthor: Herbert\nrating: 5\n---\n");
    writeFile(dir.filePath(QStringLiteral("Emma.md")), "---\nrating: 3\n---\n");
    const QString basePath = dir.filePath(QStringLiteral("List.base"));
    writeFile(basePath, "filters:\n  and:\n    - rating > 0\nviews:\n  - type: list\n    name: L\n    order:\n"
                        "      - file.name\n      - author\n      - rating\n    separator: \" | \"\n");
    QSettings().remove(QStringLiteral("session"));
    QSettings().remove(QStringLiteral("window"));
    MainWindow window;
    window.resize(900, 600);
    window.show();
    window.openFolder(dir.path());
    CHECK(window.openFile(basePath));
    BaseView *base = nullptr;
    for (EditorTab *candidate : window.findChildren<EditorTab *>())
        base = candidate->baseView() ? candidate->baseView() : base;
    CHECK(base != nullptr);
    if (!base)
        return;
    CHECK(waitFor([&] { return base->hasContext() && base->result().total == 2; }));
    CHECK(base->result().type == u"list");
    auto *list = base->findChild<QTextBrowser *>(QStringLiteral("baseList"));
    CHECK(list && list->isVisible());
    if (!list)
        return;
    // Empty properties are left out; the separator comes from the view.
    QStringList lines = list->toPlainText().split(u'\n', Qt::SkipEmptyParts);
    for (QString &line : lines)
        line = line.trimmed();
    CHECK(lines.size() == 2);
    CHECK(lines.value(0).endsWith(QStringLiteral("Dune | Herbert | 5")));
    CHECK(lines.value(1).endsWith(QStringLiteral("Emma | 3")));
    CHECK(list->toHtml().contains(QStringLiteral("href=\"#")));

    // Properties nested under the first, numbered; Emma has no author: only her rating is nested.
    EditorTab *tab = nullptr;
    for (EditorTab *candidate : window.findChildren<EditorTab *>())
        tab = candidate->baseView() == base ? candidate : tab;
    CHECK(tab != nullptr);
    if (tab) {
        tab->editor()->replaceAll(QStringLiteral("filters:\n  and:\n    - rating > 0\nviews:\n  - type: list\n    name: L\n"
                                                 "    order:\n      - file.name\n      - author\n      - rating\n"
                                                 "    markers: number\n    indentProperties: true\n"));
        CHECK(waitFor([&] { return list->toPlainText().contains(QStringLiteral("Herbert\n")); }));
        lines = list->toPlainText().split(u'\n', Qt::SkipEmptyParts);
        for (QString &line : lines)
            line = line.trimmed();
        CHECK(lines.size() == 5); // Dune, Herbert, 5, Emma, 3
        // Numbered items, with their properties in a nested list.
        QTextBlock dune = list->document()->firstBlock();
        while (dune.isValid() && dune.text().trimmed() != QStringLiteral("Dune"))
            dune = dune.next();
        CHECK(dune.isValid() && dune.textList() && dune.textList()->format().style() == QTextListFormat::ListDecimal);
        const QTextBlock herbert = dune.next();
        CHECK(herbert.textList() && herbert.textList() != dune.textList() && herbert.textList()->format().indent() > dune.textList()->format().indent());
        tab->editor()->document()->setModified(false);
    }
    window.close();
}
