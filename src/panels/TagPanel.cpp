#include "panels/TagPanel.h"

#include "app/AppSettings.h"
#include "notes/NoteIndex.h"

#include <QHeaderView>
#include <QLabel>
#include <QLineEdit>
#include <QMenu>
#include <QSet>
#include <QTreeWidget>
#include <QVBoxLayout>

namespace {
constexpr int tagRole = Qt::UserRole;
}

TagPanel::TagPanel(NoteIndex *index, QWidget *parent)
    : QWidget(parent)
    , m_index(index)
    , m_filter(new QLineEdit(this))
    , m_tree(new QTreeWidget(this))
    , m_empty(new QLabel(this))
{
    m_tree->setColumnCount(2);
    m_tree->setHeaderHidden(true);
    m_tree->setFrameShape(QFrame::NoFrame);
    m_tree->setIndentation(14);
    m_tree->setRootIsDecorated(true);
    m_tree->header()->setStretchLastSection(false);
    m_tree->header()->setSectionResizeMode(0, QHeaderView::Stretch);
    m_tree->header()->setSectionResizeMode(1, QHeaderView::ResizeToContents);
    m_empty->setAlignment(Qt::AlignCenter);
    m_empty->setWordWrap(true);
    m_empty->setForegroundRole(QPalette::PlaceholderText);
    m_filter->setPlaceholderText(tr("Filter tags…"));
    m_filter->setClearButtonEnabled(true);
    connect(m_filter, &QLineEdit::textChanged, this, &TagPanel::rebuild);
    auto *layout = new QVBoxLayout(this);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->addWidget(m_filter);
    layout->addWidget(m_tree);
    layout->addWidget(m_empty);
    layout->addStretch();

    connect(m_index, &NoteIndex::changed, this, [this] {
        if (isVisible())
            rebuild();
    });
    connect(m_tree, &QTreeWidget::itemClicked, this,
            [this](QTreeWidgetItem *item) { emit tagActivated(item->data(0, tagRole).toString()); });
    m_tree->setContextMenuPolicy(Qt::CustomContextMenu);
    connect(m_tree, &QWidget::customContextMenuRequested, this, [this](const QPoint &pos) {
        QMenu menu(this);
        if (QTreeWidgetItem *item = m_tree->itemAt(pos)) {
            const QString tag = item->data(0, tagRole).toString();
            menu.addAction(tr("&Rename Tag…"), this, [this, tag] {
                QMetaObject::invokeMethod(this, [this, tag] { emit renameRequested(tag); }, Qt::QueuedConnection);
            });
            menu.addSeparator();
        }
        QAction *byName = menu.addAction(tr("Sort by &Name"), this, [this] { setSortByCount(false); });
        QAction *byCount = menu.addAction(tr("Sort by &Count"), this, [this] { setSortByCount(true); });
        byName->setCheckable(true);
        byCount->setCheckable(true);
        byName->setChecked(!sortByCount());
        byCount->setChecked(sortByCount());
        menu.addSeparator();
        QAction *nestedTags = menu.addAction(tr("Show N&ested Tags"), this, [this](bool on) { setNested(on); });
        nestedTags->setCheckable(true);
        nestedTags->setChecked(nested());
        menu.exec(m_tree->viewport()->mapToGlobal(pos));
    });
    rebuild();
}

bool TagPanel::sortByCount() const
{
    return AppSettings::instance().value(QStringLiteral("tags/sortByCount"), false).toBool();
}

void TagPanel::setSortByCount(bool byCount)
{
    AppSettings::instance().setValue(QStringLiteral("tags/sortByCount"), byCount);
    rebuild();
}

bool TagPanel::nested() const
{
    return AppSettings::instance().value(QStringLiteral("tags/nested"), true).toBool();
}

void TagPanel::setNested(bool nested)
{
    AppSettings::instance().setValue(QStringLiteral("tags/nested"), nested);
    rebuild();
}

void TagPanel::showEvent(QShowEvent *event)
{
    QWidget::showEvent(event);
    rebuild();
}

void TagPanel::rebuild()
{
    const QHash<QString, int> counts = m_index->tagCounts();
    const QStringList all = counts.keys();
    const bool tree = nested();
    // The filter keeps matching tags, and (nested) the tags above them.
    const QString filter = m_filter->text().trimmed().remove(u'#');
    QSet<QString> kept;
    for (const QString &tag : all) {
        if (!tag.contains(filter, Qt::CaseInsensitive))
            continue;
        kept.insert(tag);
        for (qsizetype slash = tag.lastIndexOf(u'/'); tree && slash > 0; slash = tag.lastIndexOf(u'/', slash - 1))
            kept.insert(tag.left(slash));
    }
    QStringList tags(kept.cbegin(), kept.cend());
    tags.sort(Qt::CaseInsensitive);
    m_tree->clear();
    m_tree->setRootIsDecorated(tree);
    QHash<QString, QTreeWidgetItem *> items;
    for (const QString &tag : std::as_const(tags)) {
        const int slash = tree ? int(tag.lastIndexOf(u'/')) : -1;
        QTreeWidgetItem *parent = slash > 0 ? items.value(tag.left(slash)) : nullptr;
        auto *item = parent ? new QTreeWidgetItem(parent) : new QTreeWidgetItem(m_tree);
        item->setText(0, u'#' + (parent ? tag.mid(slash + 1) : tag));
        item->setText(1, QString::number(counts.value(tag)));
        item->setData(1, Qt::DisplayRole, counts.value(tag)); // sorted as a number
        item->setTextAlignment(1, Qt::AlignRight | Qt::AlignVCenter);
        item->setForeground(1, palette().brush(QPalette::PlaceholderText));
        item->setToolTip(0, u'#' + tag);
        item->setData(0, tagRole, tag);
        items.insert(tag, item);
    }
    if (!filter.isEmpty())
        m_tree->expandAll();
    const bool empty = tags.isEmpty();
    if (sortByCount()) // most used first, at every level
        m_tree->sortItems(1, Qt::DescendingOrder);
    m_tree->setVisible(!empty);
    m_filter->setVisible(!all.isEmpty());
    m_empty->setVisible(empty);
    m_empty->setText(m_index->root().isEmpty() ? tr("Open a folder to see its tags.")
                     : m_index->scanning()     ? tr("Reading notes…")
                     : !all.isEmpty()          ? tr("No tags match.")
                                               : tr("No tags in this folder."));
}
