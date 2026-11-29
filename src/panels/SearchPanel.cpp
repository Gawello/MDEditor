#include "panels/SearchPanel.h"

#include "app/AppSettings.h"
#include "app/Background.h"
#include "app/Bookmarks.h"
#include "editor/MarkdownEditor.h"
#include "notes/NoteIndex.h"
#include "notes/SearchQuery.h"
#include "syntax/Syntax.h"

#include <QCheckBox>
#include <QClipboard>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QGuiApplication>
#include <QHBoxLayout>
#include <QHash>
#include <QLabel>
#include <QLineEdit>
#include <QMenu>
#include <QRegularExpression>
#include <QToolButton>
#include <QTreeWidget>
#include <QVBoxLayout>

namespace {

constexpr int pathRole = Qt::UserRole;
constexpr int lineRole = Qt::UserRole + 1;
constexpr int columnRole = Qt::UserRole + 2;
constexpr int lengthRole = Qt::UserRole + 3;
constexpr qint64 maxFileSize = 8 * 1024 * 1024;

bool searchable(const QString &path)
{
    const QFileInfo info(path);
    const QString suffix = info.suffix().toLower();
    // Never destroyed: searches run on detached threads that may outlive main().
    static const QStringList &text = *new QStringList{"txt", "log", "csv", "tsv", "rst", "adoc", "org", "tex", "bib"};
    return MarkdownEditor::isMarkdownFile(path) || text.contains(suffix)
        || syntax::languageForFileName(std::u16string_view(reinterpret_cast<const char16_t *>(info.fileName().utf16()),
                                                           size_t(info.fileName().size())))
        != 0;
}

} // namespace

SearchPanel::SearchPanel(NoteIndex *index, QWidget *parent)
    : QWidget(parent)
    , m_index(index)
    , m_field(new QLineEdit(this))
    , m_case(new QCheckBox(tr("Match case"), this))
    , m_regex(new QCheckBox(tr("Regex"), this))
    , m_status(new QLabel(this))
    , m_results(new QTreeWidget(this))
{
    m_field->setPlaceholderText(tr("Search in folder…"));
    m_field->setToolTip(tr("Words must all be in a note. Also: \"exact phrase\", -excluded, a OR b, path:, file:, tag:, "
                           "line:(…), section:(…), block:(…), task:, task-todo:, task-done:, match-case:"));
    m_field->setClearButtonEnabled(true);
    m_status->setForegroundRole(QPalette::PlaceholderText);
    m_status->setWordWrap(true);
    m_results->setHeaderHidden(true);
    m_results->setFrameShape(QFrame::NoFrame);
    m_results->setIndentation(12);
    m_results->setUniformRowHeights(true);

    auto *options = new QHBoxLayout;
    options->setContentsMargins(0, 0, 0, 0);
    options->addWidget(m_case);
    options->addWidget(m_regex);
    options->addStretch();
    // Obsidian's "Bookmark current search": the star shows whether this query is bookmarked.
    m_bookmark = new QToolButton(this);
    m_bookmark->setObjectName(QStringLiteral("bookmarkSearch"));
    m_bookmark->setAutoRaise(true);
    options->addWidget(m_bookmark);
    m_more = new QToolButton(this);
    m_more->setText(QStringLiteral("⋯"));
    m_more->setToolTip(tr("Sort, collapse, copy results"));
    m_more->setAutoRaise(true);
    options->addWidget(m_more);
    connect(m_more, &QToolButton::clicked, this, &SearchPanel::showMenu);
    connect(m_bookmark, &QToolButton::clicked, this, [this] {
        if (!text().trimmed().isEmpty())
            Bookmarks::toggle(Bookmarks::searchKey(text().trimmed()));
    });
    connect(m_field, &QLineEdit::textChanged, this, &SearchPanel::updateBookmark);
    connect(&AppSettings::instance(), &AppSettings::changed, this, [this](const QString &key) {
        if (key == QLatin1String(AppSettings::bookmarksKey))
            updateBookmark();
    });
    updateBookmark();
    m_scopeRow = new QWidget(this);
    m_scopeLabel = new QLabel(m_scopeRow);
    m_scopeLabel->setForegroundRole(QPalette::PlaceholderText);
    auto *clearScope = new QToolButton(m_scopeRow);
    clearScope->setText(QStringLiteral("✕"));
    clearScope->setAutoRaise(true);
    clearScope->setToolTip(tr("Search the whole folder"));
    connect(clearScope, &QToolButton::clicked, this, [this] { setScope(QString()); });
    auto *scopeLayout = new QHBoxLayout(m_scopeRow);
    scopeLayout->setContentsMargins(0, 0, 0, 0);
    scopeLayout->addWidget(m_scopeLabel, 1);
    scopeLayout->addWidget(clearScope);
    m_scopeRow->hide();

    auto *layout = new QVBoxLayout(this);
    layout->setContentsMargins(6, 6, 6, 0);
    layout->addWidget(m_scopeRow);
    layout->addWidget(m_field);
    layout->addLayout(options);
    layout->addWidget(m_status);
    layout->addWidget(m_results, 1);

    connect(m_field, &QLineEdit::returnPressed, this, &SearchPanel::search);
    connect(m_case, &QCheckBox::toggled, this, &SearchPanel::search);
    connect(m_regex, &QCheckBox::toggled, this, &SearchPanel::search);
    connect(&m_watcher, &QFutureWatcher<QList<FileMatches>>::finished, this, [this] {
        const QList<FileMatches> results = m_watcher.result();
        int count = 0;
        for (const FileMatches &file : results)
            count += int(file.matches.size());
        showResults(results, count >= maxMatches);
    });
    connect(m_results, &QTreeWidget::itemActivated, this, [this](QTreeWidgetItem *item) {
        emit openRequested(item->data(0, pathRole).toString(), item->data(0, lineRole).toInt(),
                           item->data(0, columnRole).toInt(), item->data(0, lengthRole).toInt());
    });
    connect(m_results, &QTreeWidget::itemClicked, m_results, &QTreeWidget::itemActivated);
}

SearchPanel::~SearchPanel()
{
    if (m_cancel)
        *m_cancel = true;
}

void SearchPanel::setScope(const QString &folder)
{
    m_scope = folder.isEmpty() ? QString() : QDir::cleanPath(folder);
    const QString shown = m_index->root().isEmpty() || m_scope == m_index->root() ? QDir(m_scope).dirName()
                                                                                  : QDir(m_index->root()).relativeFilePath(m_scope);
    m_scopeLabel->setText(tr("In: %1").arg(shown));
    m_scopeRow->setVisible(!m_scope.isEmpty());
    if (!m_field->text().isEmpty())
        search();
}

void SearchPanel::focusSearch(const QString &text)
{
    if (!text.isEmpty()) {
        m_field->setText(text);
        search();
    }
    m_field->setFocus();
    m_field->selectAll();
}

QList<SearchPanel::FileMatches> SearchPanel::run(const QStringList &files, const Query &query,
                                                const std::atomic<bool> *cancel)
{
    QList<FileMatches> results;
    QRegularExpression pattern;
    if (query.regex) {
        pattern.setPattern(query.text);
        if (!query.caseSensitive)
            pattern.setPatternOptions(QRegularExpression::CaseInsensitiveOption);
        if (!pattern.isValid())
            return results;
    }
    const Qt::CaseSensitivity cs = query.caseSensitive ? Qt::CaseSensitive : Qt::CaseInsensitive;
    int total = 0;
    // Obsidian's syntax (path:, tag:, line:(…), "phrase", -word, OR…): whole notes match, the lines show why.
    if (!query.regex && SearchQuery::hasOperators(query.text)) {
        const SearchQuery parsed = SearchQuery::parse(query.text, cs);
        if (parsed.isEmpty())
            return results;
        const QDir root(query.root);
        for (const QString &path : files) {
            if ((cancel && *cancel) || total >= maxMatches)
                break;
            if (!searchable(path))
                continue;
            QFile file(path);
            if (file.size() > maxFileSize || !file.open(QIODevice::ReadOnly))
                continue;
            const QByteArray bytes = file.readAll();
            if (bytes.left(65536).contains('\0'))
                continue;
            QString text = QString::fromUtf8(bytes);
            text.remove(u'\r');
            const QString relative = query.root.isEmpty() ? QFileInfo(path).fileName() : root.relativeFilePath(path);
            if (!parsed.matches(relative, text))
                continue;
            FileMatches found{path, {}};
            const QStringList lines = text.split(u'\n');
            for (const SearchQuery::Hit &hit : parsed.hits(text)) {
                found.matches.append({hit.line, hit.column, hit.length, lines.value(hit.line)});
                ++total;
            }
            if (found.matches.isEmpty()) // matched by its path, name or tags only
                found.matches.append({0, 0, 0, lines.value(0)});
            results << found;
        }
        return results;
    }
    for (const QString &path : files) {
        if ((cancel && *cancel) || total >= maxMatches)
            break;
        if (!searchable(path))
            continue;
        QFile file(path);
        if (file.size() > maxFileSize || !file.open(QIODevice::ReadOnly))
            continue;
        const QByteArray bytes = file.readAll();
        if (bytes.left(65536).contains('\0'))
            continue; // binary after all
        const QString text = QString::fromUtf8(bytes);
        FileMatches found{path, {}};
        int lineNumber = 0;
        for (QStringView line : QStringView(text).split(u'\n')) {
            if (line.endsWith(u'\r'))
                line.chop(1);
            const auto add = [&](int column, int length) {
                found.matches.append({lineNumber, column, length, line.toString()});
                ++total;
            };
            if (query.regex) {
                auto it = pattern.globalMatchView(line);
                while (it.hasNext() && total < maxMatches) {
                    const QRegularExpressionMatch match = it.next();
                    if (match.capturedLength() > 0)
                        add(int(match.capturedStart()), int(match.capturedLength()));
                }
            } else {
                for (qsizetype at = line.indexOf(query.text, 0, cs); at >= 0 && total < maxMatches;
                     at = line.indexOf(query.text, at + query.text.size(), cs))
                    add(int(at), int(query.text.size()));
            }
            ++lineNumber;
        }
        if (!found.matches.isEmpty())
            results << found;
    }
    return results;
}

QString SearchPanel::text() const
{
    return m_field->text();
}

void SearchPanel::updateBookmark()
{
    const QString query = text().trimmed();
    const bool marked = !query.isEmpty() && Bookmarks::contains(Bookmarks::searchKey(query));
    m_bookmark->setEnabled(!query.isEmpty());
    m_bookmark->setText(marked ? QStringLiteral("★") : QStringLiteral("☆"));
    m_bookmark->setToolTip(marked ? tr("Remove the bookmark for this search") : tr("Bookmark this search"));
}

void SearchPanel::search()
{
    if (m_cancel)
        *m_cancel = true;
    m_results->clear();
    m_shown.clear();
    const Query query{m_field->text(), m_case->isChecked(), m_regex->isChecked(), m_index->root()};
    if (query.text.isEmpty()) {
        m_status->clear();
        return;
    }
    if (m_index->root().isEmpty()) {
        m_status->setText(tr("Open a folder to search in it."));
        return;
    }
    if (query.regex && !QRegularExpression(query.text).isValid()) {
        m_status->setText(tr("Invalid regular expression: %1").arg(QRegularExpression(query.text).errorString()));
        return;
    }
    m_status->setText(tr("Searching…"));
    m_cancel = std::make_shared<std::atomic<bool>>(false);
    const auto cancel = m_cancel;
    QStringList files = m_index->files();
    if (!m_scope.isEmpty()) {
        const QString prefix = m_scope + u'/';
        files.erase(std::remove_if(files.begin(), files.end(), [&prefix](const QString &file) { return !file.startsWith(prefix); }),
                    files.end());
    }
    const Sort order = sort();
    m_watcher.setFuture(runInBackground([files, query, cancel, order] {
        QList<FileMatches> results = run(files, query, cancel.get());
        sortResults(results, order);
        return results;
    }));
}

SearchPanel::Sort SearchPanel::sort() const
{
    return Sort(std::clamp(AppSettings::instance().value(QStringLiteral("search/sort"), 0).toInt(), 0, 5));
}

void SearchPanel::setSort(Sort sort)
{
    AppSettings::instance().setValue(QStringLiteral("search/sort"), int(sort));
    if (!m_shown.isEmpty() && !m_field->text().isEmpty())
        search();
}

void SearchPanel::sortResults(QList<FileMatches> &results, Sort sort)
{
    const auto name = [](const QString &path) { return QFileInfo(path).fileName(); };
    if (sort == Sort::NameAscending || sort == Sort::NameDescending) {
        std::stable_sort(results.begin(), results.end(), [&](const FileMatches &a, const FileMatches &b) {
            const int c = name(a.path).compare(name(b.path), Qt::CaseInsensitive);
            return sort == Sort::NameAscending ? c < 0 : c > 0;
        });
        return;
    }
    const bool created = sort == Sort::CreatedNewest || sort == Sort::CreatedOldest;
    const bool newest = sort == Sort::ModifiedNewest || sort == Sort::CreatedNewest;
    QHash<QString, QDateTime> times;
    for (const FileMatches &file : std::as_const(results)) {
        const QFileInfo info(file.path);
        times.insert(file.path, created && info.birthTime().isValid() ? info.birthTime() : info.lastModified());
    }
    std::stable_sort(results.begin(), results.end(), [&](const FileMatches &a, const FileMatches &b) {
        return newest ? times.value(a.path) > times.value(b.path) : times.value(a.path) < times.value(b.path);
    });
}

QString SearchPanel::resultsAsMarkdown() const
{
    // Links as the note-link settings write them, as if from a note at the folder's top.
    const QString from = QDir(m_index->root()).filePath(QStringLiteral("_.md"));
    QStringList lines;
    for (const FileMatches &file : m_shown)
        lines << QStringLiteral("- ") + MarkdownEditor::linkTo(file.path, from);
    return lines.join(u'\n');
}

void SearchPanel::showMenu()
{
    QMenu menu(this);
    QMenu *order = menu.addMenu(tr("&Sort"));
    const std::pair<Sort, QString> sorts[] = {
        {Sort::NameAscending, tr("File name (A to Z)")},        {Sort::NameDescending, tr("File name (Z to A)")},
        {Sort::ModifiedNewest, tr("Modified time (new to old)")}, {Sort::ModifiedOldest, tr("Modified time (old to new)")},
        {Sort::CreatedNewest, tr("Created time (new to old)")},   {Sort::CreatedOldest, tr("Created time (old to new)")}};
    for (const auto &[value, text] : sorts) {
        QAction *action = order->addAction(text, this, [this, value] { setSort(value); });
        action->setCheckable(true);
        action->setChecked(sort() == value);
    }
    QAction *collapse = menu.addAction(tr("&Collapse Results"), this, [this](bool on) {
        AppSettings::instance().setValue(QStringLiteral("search/collapsed"), on);
        on ? m_results->collapseAll() : m_results->expandAll();
    });
    collapse->setCheckable(true);
    collapse->setChecked(AppSettings::instance().value(QStringLiteral("search/collapsed"), false).toBool());
    menu.addSeparator();
    QAction *copy = menu.addAction(tr("C&opy Search Results"), this,
                                   [this] { QGuiApplication::clipboard()->setText(resultsAsMarkdown()); });
    copy->setEnabled(!m_shown.isEmpty());
    menu.exec(m_more->mapToGlobal(QPoint(0, m_more->height())));
}

void SearchPanel::showResults(const QList<FileMatches> &results, bool truncated)
{
    m_results->clear();
    m_shown = results;
    const QDir root(m_index->root());
    int count = 0;
    for (const FileMatches &file : results) {
        auto *top = new QTreeWidgetItem(m_results);
        top->setText(0, QStringLiteral("%1  (%2)").arg(root.relativeFilePath(file.path)).arg(file.matches.size()));
        top->setToolTip(0, QDir::toNativeSeparators(file.path));
        top->setData(0, pathRole, file.path);
        top->setData(0, lineRole, file.matches.isEmpty() ? 0 : file.matches.first().line);
        QFont bold = top->font(0);
        bold.setBold(true);
        top->setFont(0, bold);
        for (const Match &match : file.matches) {
            auto *row = new QTreeWidgetItem(top);
            // A window around the match, so it's visible in a narrow panel.
            const int from = std::max(0, match.column - 24);
            QString snippet = match.text.mid(from, 120).trimmed();
            if (from > 0)
                snippet.prepend(u'…');
            row->setText(0, QStringLiteral("%1: %2").arg(match.line + 1).arg(snippet));
            row->setToolTip(0, match.text.left(400));
            row->setData(0, pathRole, file.path);
            row->setData(0, lineRole, match.line);
            row->setData(0, columnRole, match.column);
            row->setData(0, lengthRole, match.length);
            ++count;
        }
    }
    if (!AppSettings::instance().value(QStringLiteral("search/collapsed"), false).toBool())
        m_results->expandAll();
    if (results.isEmpty())
        m_status->setText(tr("No matches."));
    else if (truncated)
        m_status->setText(tr("First %n match(es)", nullptr, count) + u' ' + tr("in %n file(s).", nullptr, int(results.size())));
    else
        m_status->setText(tr("%n match(es)", nullptr, count) + u' ' + tr("in %n file(s).", nullptr, int(results.size())));
}

void SearchPanel::showTag(const QString &tag)
{
    if (m_cancel)
        *m_cancel = true;
    m_field->setText(u'#' + tag);
    QList<FileMatches> results;
    QStringList paths;
    for (const auto &note : m_index->notes()) {
        for (const std::u16string &name : note->scan.tags) {
            const QString value = QString::fromStdU16String(name);
            if (value.compare(tag, Qt::CaseInsensitive) == 0 || value.startsWith(tag + u'/', Qt::CaseInsensitive)) {
                paths << note->path;
                break;
            }
        }
    }
    paths.sort(Qt::CaseInsensitive);
    if (sort() == Sort::NameDescending)
        std::reverse(paths.begin(), paths.end()); // times would need the disk here: only names change the order
    // The lines with the tag, found like a search (frontmatter tags give the file alone).
    const QString escaped = QRegularExpression::escape(tag);
    const Query query{QStringLiteral("(?<!\\S)#%1(?:/[^\\s]*)?(?![\\w/-])").arg(escaped), false, true, {}};
    QList<FileMatches> lines = run(paths, query, nullptr);
    for (const QString &path : std::as_const(paths)) {
        auto it = std::find_if(lines.begin(), lines.end(), [&](const FileMatches &f) { return f.path == path; });
        results << (it != lines.end() ? *it : FileMatches{path, {}});
    }
    showResults(results, false);
    m_status->setText(tr("%n note(s) tagged #%1", nullptr, int(paths.size())).arg(tag));
}
