#include "TestHarness.h"
#include "notes/SearchQuery.h"
#include "panels/SearchPanel.h"
#include "panels/PropertiesPanel.h"
#include "notes/NoteIndex.h"

#include <QCoreApplication>
#include <QElapsedTimer>
#include <QTreeWidget>

#include <QDir>
#include <QFile>
#include <QTemporaryDir>

namespace {

const QString meeting = QStringLiteral("---\ntags: [work]\n---\n# Meeting\nWe talked about the budget.\n\n## Actions\n"
                                       "- [ ] send the report\n- [x] book a room\n\n## Notes\nThe report is late. #urgent\n");
const QString recipe = QStringLiteral("# Pancakes\nFlour, milk and eggs.\n- [ ] buy eggs\n");

bool hit(const QString &query, const QString &path, const QString &text)
{
    return SearchQuery::parse(query).matches(path, text);
}

} // namespace

TEST_CASE(search_syntax_like_obsidian)
{
    CHECK(SearchQuery::hasOperators(QStringLiteral("tag:work")) && SearchQuery::hasOperators(QStringLiteral("\"a b\""))
          && SearchQuery::hasOperators(QStringLiteral("a -b")) && SearchQuery::hasOperators(QStringLiteral("a OR b")));
    CHECK(!SearchQuery::hasOperators(QStringLiteral("plain words")) && !SearchQuery::hasOperators(QStringLiteral("x-y")));

    CHECK(hit("budget report", "work/Meeting.md", meeting));          // all words, anywhere
    CHECK(!hit("budget eggs", "work/Meeting.md", meeting));
    CHECK(hit("\"talked about the budget\"", "a.md", meeting));
    CHECK(!hit("\"budget talked\"", "a.md", meeting));
    CHECK(hit("report -eggs", "a.md", meeting) && !hit("report -late", "a.md", meeting));
    CHECK(hit("eggs OR budget", "a.md", meeting) && hit("eggs OR budget", "b.md", recipe));
    CHECK(hit("path:work", "work/Meeting.md", meeting) && !hit("path:work", "food/Pancakes.md", recipe));
    CHECK(hit("file:pan", "food/Pancakes.md", recipe) && !hit("file:food", "food/Pancakes.md", recipe));
    CHECK(hit("tag:work", "a.md", meeting) && hit("tag:#urgent", "a.md", meeting) && !hit("tag:work", "b.md", recipe));
    CHECK(hit("line:(report late)", "a.md", meeting) && !hit("line:(report room)", "a.md", meeting));
    CHECK(hit("section:(report late)", "a.md", meeting) && !hit("section:(budget late)", "a.md", meeting));
    CHECK(hit("task:report", "a.md", meeting) && hit("task-todo:report", "a.md", meeting));
    CHECK(!hit("task-done:report", "a.md", meeting) && hit("task-done:room", "a.md", meeting));
    CHECK(hit("task-todo:eggs", "b.md", recipe) && !hit("task:flour", "b.md", recipe));
    CHECK(hit("match-case:Meeting", "a.md", meeting) && !hit("match-case:meeting", "a.md", meeting));
    CHECK(hit("(eggs OR budget) path:work", "work/Meeting.md", meeting));
    CHECK(hit("-tag:work eggs", "b.md", recipe) && !hit("-tag:work report", "a.md", meeting));

    // The lines shown for a match.
    const QList<SearchQuery::Hit> lines = SearchQuery::parse(QStringLiteral("line:(report late)")).hits(meeting);
    CHECK(!lines.isEmpty() && lines[0].line == 7); // "- [ ] send the report" holds "report" too
}

TEST_CASE(search_panel_runs_obsidian_queries)
{
    QTemporaryDir dir;
    const auto write = [&dir](const QString &name, const QString &text) {
        QDir().mkpath(QFileInfo(dir.filePath(name)).absolutePath());
        QFile file(dir.filePath(name));
        CHECK(file.open(QIODevice::WriteOnly));
        file.write(text.toUtf8());
        return QDir::cleanPath(dir.filePath(name));
    };
    const QString a = write(QStringLiteral("work/Meeting.md"), meeting);
    const QString b = write(QStringLiteral("food/Pancakes.md"), recipe);
    SearchPanel::Query query{QStringLiteral("path:food eggs"), false, false, dir.path()};
    QList<SearchPanel::FileMatches> found = SearchPanel::run({a, b}, query, nullptr);
    CHECK(found.size() == 1 && found[0].path == b && found[0].matches.size() == 2);
    query.text = QStringLiteral("tag:work");
    found = SearchPanel::run({a, b}, query, nullptr);
    CHECK(found.size() == 1 && found[0].path == a);
}

TEST_CASE(property_search_and_panel)
{
    const QString note = QStringLiteral("---\nstatus: in progress\ntags: [a, b]\nauthors:\n  - Ann\n  - Bob\n---\ntext\n");
    CHECK(SearchQuery::parse(QStringLiteral("[status]")).matches("x.md", note));
    CHECK(SearchQuery::parse(QStringLiteral("[status:progress]")).matches("x.md", note));
    CHECK(SearchQuery::parse(QStringLiteral("[status:\"in progress\"]")).matches("x.md", note));
    CHECK(!SearchQuery::parse(QStringLiteral("[status:done]")).matches("x.md", note));
    CHECK(SearchQuery::parse(QStringLiteral("[authors:bob]")).matches("x.md", note));
    CHECK(!SearchQuery::parse(QStringLiteral("[missing]")).matches("x.md", note));
    CHECK(SearchQuery::parse(QStringLiteral("-[missing] text")).matches("x.md", note));
    CHECK(SearchQuery::hasOperators(QStringLiteral("[status]")) && !SearchQuery::hasOperators(QStringLiteral("[[link]]")));

    QTemporaryDir dir;
    for (const auto &[name, text] : {std::pair{"a.md", "---\nstatus: draft\n---\n"}, std::pair{"b.md", "---\nstatus: draft\ntype: idea\n---\n"},
                                     std::pair{"c.md", "---\nstatus: done\n---\n"}}) {
        QFile file(dir.filePath(QString::fromLatin1(name)));
        CHECK(file.open(QIODevice::WriteOnly));
        file.write(text);
    }
    NoteIndex index;
    index.setRoot(dir.path());
    QElapsedTimer timer;
    timer.start();
    while ((index.scanning() || index.notes().size() < 3) && timer.elapsed() < 5000)
        QCoreApplication::processEvents(QEventLoop::AllEvents, 20);
    PropertiesPanel panel(&index);
    panel.setAttribute(Qt::WA_DontShowOnScreen);
    panel.show();
    QTreeWidget *tree = panel.tree();
    CHECK(tree->topLevelItemCount() == 2);
    CHECK(tree->topLevelItem(0)->text(0) == "status" && tree->topLevelItem(0)->text(1) == "3");
    CHECK(tree->topLevelItem(0)->child(0)->text(0) == "draft" && tree->topLevelItem(0)->child(0)->text(1) == "2");
    QString asked;
    QObject::connect(&panel, &PropertiesPanel::searchRequested, [&asked](const QString &query) { asked = query; });
    emit tree->itemClicked(tree->topLevelItem(0)->child(0), 0);
    CHECK(asked == "[status:draft]");
}

#include "app/AppSettings.h"

#include <QApplication>
#include <QClipboard>
#include <QDateTime>
#include <QLineEdit>
#include <QSettings>

TEST_CASE(search_results_sorted_and_copied)
{
    QTemporaryDir dir;
    const auto write = [&dir](const QString &name, int ageSeconds) {
        const QString path = QDir::cleanPath(dir.filePath(name));
        QFile file(path);
        CHECK(file.open(QIODevice::WriteOnly));
        file.write("apple\n");
        file.close();
        CHECK(file.open(QIODevice::ReadWrite));
        file.setFileTime(QDateTime::currentDateTime().addSecs(-ageSeconds), QFileDevice::FileModificationTime);
        return path;
    };
    const QString b = write(QStringLiteral("b.md"), 10);
    const QString a = write(QStringLiteral("a.md"), 1000);
    const QString c = write(QStringLiteral("C.md"), 100);
    QList<SearchPanel::FileMatches> results{{c, {}}, {a, {}}, {b, {}}};
    const auto order = [&] {
        QStringList names;
        for (const auto &r : results)
            names << QFileInfo(r.path).completeBaseName();
        return names.join(u',');
    };
    SearchPanel::sortResults(results, SearchPanel::Sort::NameAscending);
    CHECK(order() == QStringLiteral("a,b,C"));
    SearchPanel::sortResults(results, SearchPanel::Sort::NameDescending);
    CHECK(order() == QStringLiteral("C,b,a"));
    SearchPanel::sortResults(results, SearchPanel::Sort::ModifiedNewest);
    CHECK(order() == QStringLiteral("b,C,a"));
    SearchPanel::sortResults(results, SearchPanel::Sort::ModifiedOldest);
    CHECK(order() == QStringLiteral("a,C,b"));

    // The panel: results in the chosen order, copied as links.
    NoteIndex index;
    index.setRoot(dir.path());
    QElapsedTimer wait;
    wait.start();
    while ((index.scanning() || index.files().size() < 3) && wait.elapsed() < 5000)
        QCoreApplication::processEvents();
    AppSettings::instance().setValue(QStringLiteral("notes/wikiLinks"), true);
    SearchPanel panel(&index);
    panel.setSort(SearchPanel::Sort::ModifiedNewest);
    panel.findChild<QLineEdit *>()->setText(QStringLiteral("apple"));
    panel.search();
    auto *tree = panel.findChild<QTreeWidget *>();
    wait.restart();
    while (tree->topLevelItemCount() < 3 && wait.elapsed() < 5000)
        QCoreApplication::processEvents();
    CHECK(tree->topLevelItemCount() == 3 && tree->topLevelItem(0)->text(0).startsWith(QStringLiteral("b.md")));
    CHECK(panel.resultsAsMarkdown() == QStringLiteral("- [[b]]\n- [[C]]\n- [[a]]"));
    panel.setSort(SearchPanel::Sort::NameAscending);
    QSettings().remove(QStringLiteral("search/sort"));
}
