#include "TestHarness.h"
#include "app/PaletteDialog.h"
#include "editor/LivePreviewHighlighter.h"
#include "editor/MarkdownEditor.h"
#include "notes/NoteIndex.h"
#include "notes/Templates.h"
#include "panels/GraphView.h"
#include "panels/OutlinePanel.h"
#include "panels/SearchPanel.h"

#include <QApplication>
#include <QDir>
#include <QElapsedTimer>
#include <QFile>
#include <QTemporaryDir>
#include <QTextBlock>
#include <QTreeWidget>

namespace {

void writeNote(const QString &path, const QString &text)
{
    QDir().mkpath(QFileInfo(path).absolutePath());
    QFile file(path);
    CHECK(file.open(QIODevice::WriteOnly));
    file.write(text.toUtf8());
}

bool waitFor(const std::function<bool()> &done)
{
    QElapsedTimer timer;
    timer.start();
    while (!done() && timer.elapsed() < 5000)
        QCoreApplication::processEvents(QEventLoop::AllEvents, 20);
    return done();
}

// A small folder of notes: links across folders, tags (nested, in frontmatter), an embed.
struct Vault {
    QTemporaryDir dir;
    QString path(const QString &relative) const { return QDir::cleanPath(dir.filePath(relative)); }

    Vault()
    {
        writeNote(path("Home.md"), "---\ntags: [start]\n---\n# Home\nSee [[Alpha]] and [b](sub/Beta.md). #idea #proj/x\n"
                                   "![[Alpha#Goals]]\n");
        writeNote(path("sub/Alpha.md"), "# Alpha\n## Goals\n- ship\n## Other\nback to [[Home]] #idea\n");
        writeNote(path("sub/Beta.md"), "# Beta\nnothing #proj/y\n");
        writeNote(path("notes.txt"), "plain text with idea inside\n");
    }
};

NoteIndex *indexOf(const Vault &vault)
{
    auto *index = new NoteIndex;
    index->setRoot(vault.dir.path());
    CHECK(waitFor([index] { return !index->scanning() && index->notes().size() == 3; }));
    return index;
}

} // namespace

TEST_CASE(note_index_reads_the_folder)
{
    Vault vault;
    std::unique_ptr<NoteIndex> index(indexOf(vault));
    CHECK(index->files().size() == 4);
    CHECK(index->resolve("Alpha", true, vault.path("Home.md")) == vault.path("sub/Alpha.md"));
    CHECK(index->resolve("sub/Beta.md", false, vault.path("Home.md")) == vault.path("sub/Beta.md"));
    CHECK(index->resolve("Home", true, vault.path("sub/Alpha.md")) == vault.path("Home.md"));
    CHECK(index->resolve("Missing", true, vault.path("Home.md")).isEmpty());

    const QHash<QString, int> tags = index->tagCounts();
    CHECK(tags.value("idea") == 2);
    CHECK(tags.value("proj") == 2); // proj/x and proj/y count for their parent
    CHECK(tags.value("proj/x") == 1);
    CHECK(tags.value("start") == 1);

    // A saved tab updates its note right away.
    index->update(vault.path("sub/Beta.md"), "# Beta\n#fresh\n");
    CHECK(index->tagCounts().value("fresh") == 1);
}

TEST_CASE(search_in_folder)
{
    Vault vault;
    std::unique_ptr<NoteIndex> index(indexOf(vault));
    const auto results = SearchPanel::run(index->files(), {"idea", false, false, {}}, nullptr);
    int matches = 0;
    for (const auto &file : results)
        matches += int(file.matches.size());
    CHECK(results.size() == 3); // Home, Alpha and notes.txt
    CHECK(matches == 3);
    const auto regex = SearchPanel::run(index->files(), {"^#+ (Goals|Beta)$", true, true, {}}, nullptr);
    CHECK(regex.size() == 2);
    CHECK(SearchPanel::run(index->files(), {"IDEA", true, false, {}}, nullptr).isEmpty());

    SearchPanel panel(index.get());
    panel.showTag("proj");
    CHECK(panel.results()->topLevelItemCount() == 2);
}

TEST_CASE(palette_matches_fuzzily)
{
    CHECK(PaletteDialog::score("alp", "Project Alpha") > 0);
    CHECK(PaletteDialog::score("xyz", "Project Alpha") < 0);
    CHECK(PaletteDialog::score("pa", "Project Alpha") > 0); // word starts
    CHECK(PaletteDialog::score("alp", "Alpha") > PaletteDialog::score("alp", "Project Alpha"));
    CHECK(PaletteDialog::score("fold", "Fold All Headings") > PaletteDialog::score("fold", "Folder Panel") - 100000);
    CHECK(PaletteDialog::score("", "anything") == 0);
}

TEST_CASE(templates_and_daily_notes)
{
    CHECK(Templates::qtDateFormat("YYYY-MM-DD") == "yyyy-MM-dd");
    CHECK(Templates::qtDateFormat("dddd, D MMMM YYYY [at] HH:mm") == "dddd, d MMMM yyyy 'at' HH:mm");
    const QDateTime when(QDate(2026, 3, 7), QTime(9, 5));
    CHECK(Templates::formatDate(when, "YYYY-MM-DD HH:mm") == "2026-03-07 09:05");
    CHECK(Templates::expand("# {{title}}\n{{date}} {{time}} {{date:YYYY}} {{ Title }}", "Note", when)
          == "# Note\n2026-03-07 09:05 2026 Note");
    CHECK(Templates::dailyNotePath("/notes", "daily", "YYYY-MM-DD", QDate(2026, 3, 7)) == "/notes/daily/2026-03-07.md");
    CHECK(Templates::dailyNotePath("/notes", "", "", QDate(2026, 3, 7)) == "/notes/2026-03-07.md");

    QTemporaryDir dir;
    writeNote(dir.filePath("templates/Meeting.md"), "x");
    writeNote(dir.filePath("templates/sub/Daily.md"), "y");
    CHECK(Templates::templateFiles(dir.filePath("templates")).size() == 2);
    CHECK(Templates::templateFiles(dir.filePath("none")).isEmpty());
}

TEST_CASE(folding_hides_sections)
{
    MarkdownEditor editor;
    editor.resize(700, 500);
    editor.setMarkdown("# A\ntext\n## B\n- item\n  - child\n# C\n> [!note]- Folded\n> body\nend");
    QCoreApplication::processEvents();
    QTextDocument *doc = editor.document();
    const auto visible = [doc](int n) { return doc->findBlockByNumber(n).isVisible(); };

    // "[!note]-" starts folded.
    CHECK(waitFor([&] { return !visible(7); }));
    CHECK(editor.isFolded(doc->findBlockByNumber(6)));
    CHECK(visible(8)); // "end" isn't part of the callout

    CHECK(editor.toggleFold(doc->findBlockByNumber(0)));
    CHECK(!visible(1) && !visible(4) && visible(5));
    CHECK(!editor.toggleFold(doc->findBlockByNumber(1))); // a paragraph has nothing to fold

    // Moving the cursor into hidden text unfolds it.
    QTextCursor cursor(doc->findBlockByNumber(4));
    editor.setTextCursor(cursor);
    CHECK(visible(4) && visible(1));

    editor.setAllFolded(true);
    CHECK(!visible(1) && !visible(6));
    editor.setAllFolded(false);
    for (int i = 0; i < doc->blockCount(); ++i)
        CHECK(visible(i));

    // Edits keep the fold attached to its heading.
    CHECK(editor.toggleFold(doc->findBlockByNumber(2)));
    QTextCursor top(doc);
    top.insertText("intro\n");
    QCoreApplication::processEvents();
    CHECK(editor.isFolded(doc->findBlockByNumber(3)) && !visible(4) && !visible(5));
}

TEST_CASE(outline_follows_the_note)
{
    MarkdownEditor editor;
    editor.setMarkdown("# One\ntext\n## Two\n```\n# not\n```\n### Three\n# Four");
    OutlinePanel outline;
    outline.setAttribute(Qt::WA_DontShowOnScreen);
    outline.show();
    outline.setEditor(&editor);
    QTreeWidget *tree = outline.tree();
    CHECK(tree->topLevelItemCount() == 2);
    CHECK(tree->topLevelItem(0)->text(0) == "One");
    CHECK(tree->topLevelItem(0)->childCount() == 1 && tree->topLevelItem(0)->child(0)->child(0)->text(0) == "Three");
    // The filter keeps matches and the headings above them; collapse all and back.
    outline.setFilter(QStringLiteral("thr"));
    CHECK(!tree->topLevelItem(0)->isHidden() && !tree->topLevelItem(0)->child(0)->child(0)->isHidden());
    CHECK(tree->topLevelItem(1)->isHidden()); // Four
    outline.setFilter(QString());
    CHECK(!tree->topLevelItem(1)->isHidden());
    outline.setCollapsed(true);
    CHECK(!tree->topLevelItem(0)->isExpanded());
    outline.setCollapsed(false);
    CHECK(tree->topLevelItem(0)->isExpanded());

    editor.moveCursor(QTextCursor::End);
    editor.insertPlainText("\n## Five");
    CHECK(waitFor([tree] { return tree->topLevelItemCount() == 2 && tree->topLevelItem(1)->childCount() == 1; }));
    CHECK(tree->currentItem() && tree->currentItem()->text(0) == "Five");
    editor.setMarkdownMode(false);
    CHECK(tree->topLevelItemCount() == 0);
}

TEST_CASE(embeds_and_footnotes_render)
{
    Vault vault;
    std::unique_ptr<NoteIndex> index(indexOf(vault));
    NoteIndex *raw = index.get();
    MarkdownEditor::setLinkResolver(
        [raw](const QString &target, bool wiki, const QString &from) { return raw->resolve(target, wiki, from); });

    MarkdownEditor editor;
    editor.setAttribute(Qt::WA_DontShowOnScreen);
    editor.resize(800, 600);
    editor.show();
    editor.setDocumentPath(vault.path("Home.md"));
    editor.setMarkdown("first\n![[Alpha#Goals]]\n![[Missing]]\ntext[^1]\n\n[^1]: The note.");
    QCoreApplication::processEvents();
    const auto data = [&editor](int n) {
        return static_cast<const BlockData *>(editor.document()->findBlockByNumber(n).userData());
    };
    CHECK(data(1) && data(1)->imageShown);  // the note is drawn in place of the line
    CHECK(data(2) && !data(2)->imageShown); // a missing note stays a link
    // The footnote label is a superscript outside the cursor line.
    const QTextBlock block = editor.document()->findBlockByNumber(3);
    bool superscript = false;
    for (const QTextLayout::FormatRange &range : block.layout()->formats()) {
        if (range.format.verticalAlignment() == QTextCharFormat::AlignSuperScript)
            superscript = true;
    }
    CHECK(superscript);
    MarkdownEditor::setLinkResolver({});
}

TEST_CASE(graph_links_notes)
{
    Vault vault;
    std::unique_ptr<NoteIndex> index(indexOf(vault));
    GraphView graph(index.get());
    CHECK(graph.nodeCount() == 3);
    CHECK(graph.edgeCount() == 2); // Home-Alpha (both ways counts once), Home-Beta
    for (int i = 0; i < 400 && !graph.settled(); ++i)
        graph.step();
    CHECK(graph.settled());

    graph.setCurrent(vault.path("sub/Beta.md"));
    graph.setLocal(true);
    CHECK(graph.nodeCount() == 2 && graph.edgeCount() == 1);
}

TEST_CASE(graph_settings_filter_and_add_nodes)
{
    QTemporaryDir dir;
    writeNote(dir.filePath("A.md"), "[[B]] [[Nowhere]] ![[pic.png]] #red\n");
    writeNote(dir.filePath("B.md"), "[[C]] #red/dark\n");
    writeNote(dir.filePath("C.md"), "[[D]]\n");
    writeNote(dir.filePath("D.md"), "end\n");
    writeNote(dir.filePath("work/Lonely.md"), "nothing\n");
    writeNote(dir.filePath("pic.png"), "png");
    NoteIndex index;
    index.setRoot(dir.path());
    CHECK(waitFor([&index] { return !index.scanning() && index.notes().size() == 5; }));
    GraphView graph(&index);
    QStringList names = graph.nodeNames();
    names.sort();
    CHECK((names == QStringList{"A", "B", "C", "D", "Lonely"}));

    GraphView::Settings settings;
    settings.tags = true;
    settings.attachments = true;
    settings.existingOnly = false;
    graph.setSettings(settings);
    names = graph.nodeNames();
    CHECK(names.contains("#red") && names.contains("#red/dark") && names.contains("pic.png") && names.contains("Nowhere"));
    CHECK(graph.kindOf("#red") == GraphView::Kind::Tag && graph.kindOf("pic.png") == GraphView::Kind::Attachment
          && graph.kindOf("Nowhere") == GraphView::Kind::Missing);

    settings = {};
    settings.orphans = false;
    graph.setSettings(settings);
    CHECK(!graph.nodeNames().contains("Lonely"));
    settings = {};
    settings.filter = QStringLiteral("work");
    graph.setSettings(settings);
    CHECK(graph.nodeNames() == QStringList{"Lonely"});
    settings.filter = QStringLiteral("tag:red");
    graph.setSettings(settings);
    names = graph.nodeNames();
    names.sort();
    CHECK((names == QStringList{"A", "B"})); // #red/dark counts for #red

    // Color groups: the first matching group colors a note.
    settings = {};
    settings.groups = {{QStringLiteral("tag:red/dark"), QColor(Qt::blue)}, {QStringLiteral("tag:red"), QColor(Qt::red)},
                       {QStringLiteral("work"), QColor(Qt::green)}};
    graph.setSettings(settings);
    CHECK(graph.groupOf("A") == 1);
    CHECK(graph.groupOf("B") == 0);
    CHECK(graph.groupOf("Lonely") == 2);
    CHECK(graph.groupOf("C") == -1);
    CHECK(graph.nodeNames().size() == 5); // groups only color, they don't filter

    // The local graph, one and two links away.
    settings = {};
    graph.setSettings(settings);
    graph.setCurrent(dir.filePath("A.md"));
    graph.setLocal(true);
    names = graph.nodeNames();
    names.sort();
    CHECK((names == QStringList{"A", "B"}));
    settings.depth = 2;
    graph.setSettings(settings);
    names = graph.nodeNames();
    names.sort();
    CHECK((names == QStringList{"A", "B", "C"}));
    // Forces only: the same nodes, laid out again.
    settings.repelForce = 2;
    graph.setSettings(settings);
    CHECK(graph.nodeCount() == 3);
    for (int i = 0; i < 600 && !graph.settled(); ++i)
        graph.step();
    CHECK(graph.settled());
}

#include "panels/TagPanel.h"

#include <QLineEdit>
#include <QTreeWidget>

TEST_CASE(tag_pane_filter_and_flat_view)
{
    QTemporaryDir dir;
    writeNote(dir.filePath("A.md"), "#project/alpha #project/beta #misc\n");
    writeNote(dir.filePath("B.md"), "#project/alpha\n");
    NoteIndex index;
    index.setRoot(dir.path());
    CHECK(waitFor([&index] { return !index.scanning() && index.notes().size() == 2; }));
    TagPanel panel(&index);
    panel.setNested(true);
    panel.setSortByCount(false);
    QTreeWidget *tree = panel.tree();
    CHECK(tree->topLevelItemCount() == 2); // #misc, #project
    CHECK(tree->topLevelItem(1)->text(0) == QStringLiteral("#project") && tree->topLevelItem(1)->childCount() == 2);

    panel.filterField()->setText(QStringLiteral("#alp"));
    CHECK(tree->topLevelItemCount() == 1);
    CHECK(tree->topLevelItem(0)->childCount() == 1 && tree->topLevelItem(0)->child(0)->text(0) == QStringLiteral("#alpha"));
    CHECK(tree->topLevelItem(0)->child(0)->text(1) == QStringLiteral("2"));

    panel.setNested(false);
    CHECK(tree->topLevelItemCount() == 1 && tree->topLevelItem(0)->text(0) == QStringLiteral("#project/alpha"));
    panel.filterField()->clear();
    QStringList names;
    for (int i = 0; i < tree->topLevelItemCount(); ++i)
        names << tree->topLevelItem(i)->text(0);
    CHECK((names == QStringList{"#misc", "#project", "#project/alpha", "#project/beta"}));
    panel.filterField()->setText(QStringLiteral("nothing"));
    CHECK(tree->isHidden());
    panel.setNested(true);
}

#include "app/AppSettings.h"
#include "app/EditorTab.h"
#include "app/MainWindow.h"
#include "panels/CalendarPanel.h"

#include <QCalendarWidget>
#include <QSettings>

TEST_CASE(calendar_marks_and_opens_daily_notes)
{
    QTemporaryDir dir;
    AppSettings::instance().setValue(QLatin1String(AppSettings::dailyFolderKey), QStringLiteral("Daily"));
    AppSettings::instance().setValue(QLatin1String(AppSettings::dailyFormatKey), QStringLiteral("YYYY-MM-DD"));
    AppSettings::instance().setValue(QLatin1String(AppSettings::dailyTemplateKey), QString());
    const QDate day(2026, 3, 14);
    writeNote(dir.filePath("Daily/2026-03-14.md"), "pi day\n");
    QSettings().remove(QStringLiteral("session"));
    QSettings().remove(QStringLiteral("window"));
    {
        MainWindow window;
        window.show();
        window.openFolder(dir.path());
        auto *panel = window.findChild<CalendarPanel *>();
        CHECK(panel != nullptr);
        if (panel) {
            CHECK(waitFor([&] { return panel->hasNote(day); }));
            CHECK(!panel->hasNote(day.addDays(1)));
            panel->calendar()->setCurrentPage(2026, 3);
            panel->refresh();
            CHECK(panel->calendar()->dateTextFormat(day).fontWeight() == QFont::Bold);
            CHECK(panel->calendar()->dateTextFormat(day.addDays(1)).fontWeight() != QFont::Bold);
            // A click on a day without a note creates it and opens it.
            emit panel->calendar()->clicked(day.addDays(1));
            CHECK(waitFor([&] { return QFileInfo::exists(dir.filePath("Daily/2026-03-15.md")); }));
            bool opened = false;
            for (EditorTab *tab : window.findChildren<EditorTab *>())
                opened = opened || tab->filePath().endsWith(QStringLiteral("2026-03-15.md"));
            CHECK(opened);
            CHECK(waitFor([&] { return panel->hasNote(day.addDays(1)); }));
        }
    }
    QSettings().remove(QLatin1String(AppSettings::dailyFolderKey));
    QSettings().remove(QLatin1String(AppSettings::dailyFormatKey));
}

#include "editor/EditorTheme.h"
#include "theme/ThemeManager.h"

TEST_CASE(interface_and_monospace_fonts)
{
    const QFont before = QApplication::font();
    ThemeManager::instance().applyInterfaceFont(); // the system's while none is chosen
    CHECK(QApplication::font().family() == before.family());
    QSettings().remove(QLatin1String(AppSettings::monoFontFamilyKey));
    const QString systemMono = EditorTheme::monospaceFont().family();
    AppSettings::instance().setValue(QLatin1String(AppSettings::monoFontFamilyKey), QStringLiteral("Some Mono"));
    CHECK(EditorTheme::monospaceFont().family() == QStringLiteral("Some Mono"));
    AppSettings::instance().setValue(QLatin1String(AppSettings::monoFontFamilyKey), QString());
    CHECK(EditorTheme::monospaceFont().family() == systemMono);

    AppSettings::instance().setValue(QLatin1String(AppSettings::interfaceFontFamilyKey), QStringLiteral("Some Sans"));
    ThemeManager::instance().applyInterfaceFont();
    CHECK(QApplication::font().family() == QStringLiteral("Some Sans"));
    AppSettings::instance().setValue(QLatin1String(AppSettings::interfaceFontFamilyKey), QString());
    ThemeManager::instance().applyInterfaceFont();
    CHECK(QApplication::font().family() == before.family());
}

#include "panels/OutlinePanel.h"

TEST_CASE(outline_drag_moves_sections)
{
    MarkdownEditor editor;
    editor.setMarkdown(QStringLiteral("# A\na\n## A1\na1\n# B\nb\n# C\nc\n"));
    editor.document()->setModified(false);
    OutlinePanel outline;
    outline.setAttribute(Qt::WA_DontShowOnScreen);
    outline.resize(300, 400);
    outline.show();
    outline.setEditor(&editor);
    QTreeWidget *tree = outline.tree();
    CHECK(tree->topLevelItemCount() == 3);
    const auto rectOf = [&](const QString &text) {
        const QList<QTreeWidgetItem *> found = tree->findItems(text, Qt::MatchExactly | Qt::MatchRecursive);
        return found.isEmpty() ? QRect() : tree->visualItemRect(found.first());
    };
    // C onto the upper half of A: before A.
    CHECK(outline.dropSection(6, rectOf(QStringLiteral("A")).topLeft() + QPoint(5, 2)));
    CHECK(editor.markdown() == QStringLiteral("# C\nc\n# A\na\n## A1\na1\n# B\nb\n"));
    CHECK(editor.textCursor().blockNumber() == 0);
    // A onto the lower half of B: after B's section (the end).
    CHECK(outline.dropSection(2, rectOf(QStringLiteral("B")).bottomLeft() + QPoint(5, -2)));
    CHECK(editor.markdown() == QStringLiteral("# C\nc\n# B\nb\n# A\na\n## A1\na1\n"));
    CHECK(editor.textCursor().blockNumber() == 4);
    // One undo step each.
    editor.document()->undo();
    CHECK(editor.markdown() == QStringLiteral("# C\nc\n# A\na\n## A1\na1\n# B\nb\n"));
    // Onto itself: nothing.
    CHECK(!outline.dropSection(2, rectOf(QStringLiteral("A1")).topLeft() + QPoint(5, 2)));
    outline.setEditor(nullptr);
}

TEST_CASE(accent_color_over_the_theme)
{
    const QString theme = AppSettings::instance().theme();
    AppSettings::instance().setValue(QLatin1String(AppSettings::themeKey), QStringLiteral("dark"));
    const QColor themeAccent = ThemeManager::instance().current().accent;
    AppSettings::instance().setValue(QLatin1String(AppSettings::accentKey), QStringLiteral("#2a9d8f"));
    CHECK(ThemeManager::instance().current().accent == QColor(QStringLiteral("#2a9d8f")));
    CHECK(QApplication::palette().color(QPalette::Highlight) == QColor(QStringLiteral("#2a9d8f")));
    CHECK(EditorTheme::fromPalette(QApplication::palette(), QApplication::font()).accent == QColor(QStringLiteral("#2a9d8f")));
    // The system theme gets it too.
    AppSettings::instance().setValue(QLatin1String(AppSettings::themeKey), QStringLiteral("system"));
    CHECK(QApplication::palette().color(QPalette::Highlight) == QColor(QStringLiteral("#2a9d8f")));
    // Back to the theme's own.
    AppSettings::instance().setValue(QLatin1String(AppSettings::themeKey), QStringLiteral("dark"));
    AppSettings::instance().setValue(QLatin1String(AppSettings::accentKey), QString());
    CHECK(ThemeManager::instance().current().accent == themeAccent);
    AppSettings::instance().setValue(QLatin1String(AppSettings::themeKey), theme);
    QSettings().remove(QLatin1String(AppSettings::accentKey));
}

TEST_CASE(graph_timelapse_shows_notes_in_order)
{
    QTemporaryDir dir;
    writeNote(dir.filePath("Old.md"), "[[Mid]] #topic\n");
    writeNote(dir.filePath("Mid.md"), "[[New]]\n");
    writeNote(dir.filePath("New.md"), "end\n");
    NoteIndex index;
    index.setRoot(dir.path());
    CHECK(waitFor([&index] { return !index.scanning() && index.notes().size() == 3; }));
    GraphView graph(&index);
    GraphView::Settings settings;
    settings.tags = true;
    graph.setSettings(settings);
    graph.animate({dir.filePath("Old.md"), dir.filePath("Mid.md"), dir.filePath("New.md")}, 300);
    CHECK(graph.animating());
    CHECK(graph.isShown("Old") && graph.isShown("#topic")); // a tag comes with its first note
    CHECK(!graph.isShown("Mid") && !graph.isShown("New"));
    CHECK(waitFor([&] { return graph.isShown("Mid"); }));
    CHECK(waitFor([&] { return !graph.animating(); }));
    CHECK(graph.isShown("New"));
    graph.grab();
}

#include <QCheckBox>

TEST_CASE(local_graph_command)
{
    QTemporaryDir dir;
    writeNote(dir.filePath("A.md"), "[[B]]\n");
    writeNote(dir.filePath("B.md"), "x\n");
    writeNote(dir.filePath("C.md"), "y\n");
    QSettings().remove(QStringLiteral("session"));
    QSettings().remove(QStringLiteral("window"));
    MainWindow window;
    window.show();
    window.openFolder(dir.path());
    CHECK(window.openFile(dir.filePath("A.md")));
    auto *index = window.findChild<NoteIndex *>();
    CHECK(index && waitFor([&] { return !index->scanning() && index->notes().size() == 3; }));
    QAction *local = nullptr;
    for (QAction *a : window.findChildren<QAction *>()) {
        if (a->text() == QStringLiteral("Local Graph"))
            local = a;
    }
    CHECK(local != nullptr);
    if (!local)
        return;
    local->trigger();
    auto *graph = window.findChild<GraphView *>();
    CHECK(graph && waitFor([&] { return graph->nodeCount() == 2; })); // A and B, not C
    if (auto *graphWindow = graph ? graph->window() : nullptr)
        graphWindow->close();
}
