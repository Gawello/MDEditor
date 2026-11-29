#include "bases/BaseView.h"

#include "bases/BaseData.h"
#include "editor/MarkdownEditor.h"
#include "markdown/Yaml.h"
#include "panels/FlowLayout.h"

#include <QBoxLayout>
#include <QComboBox>
#include <QFileInfo>
#include <QHeaderView>
#include <QImageReader>
#include <QLabel>
#include <QMenu>
#include <QMouseEvent>
#include <QScrollArea>
#include <QStackedWidget>
#include <QTableWidget>
#include <QTextBrowser>
#include <QToolButton>

#include <algorithm>

namespace {

QString qs(const std::u16string &text)
{
    return QString::fromStdU16String(text);
}

std::u16string us(const QString &text)
{
    return text.toStdU16String();
}

json::Value str(const QString &text)
{
    return json::Value::fromString(us(text));
}

json::Value object()
{
    json::Value v;
    v.type = json::Value::Type::Object;
    return v;
}

json::Value array()
{
    json::Value v;
    v.type = json::Value::Type::Array;
    return v;
}

// The entry `key` of an object, added (at the end) if missing.
json::Value &entry(json::Value &obj, std::u16string_view key, json::Value initial)
{
    if (obj.type != json::Value::Type::Object) {
        obj = object();
    }
    if (json::Value *found = obj.find(key))
        return *found;
    obj.object.emplace_back(std::u16string(key), std::move(initial));
    return obj.object.back().second;
}

void removeEntry(json::Value &obj, std::u16string_view key)
{
    std::erase_if(obj.object, [&](const auto &e) { return e.first == key; });
}

// How an id is written in the file: note properties without their prefix, as Obsidian does.
QString written(const QString &id)
{
    return id.startsWith(QStringLiteral("note.")) ? id.mid(5) : id;
}

const QStringList summaryKinds = {QStringLiteral("Average"),  QStringLiteral("Median"),   QStringLiteral("Min"),
                                  QStringLiteral("Max"),      QStringLiteral("Sum"),      QStringLiteral("Range"),
                                  QStringLiteral("Stddev"),   QStringLiteral("Earliest"), QStringLiteral("Latest"),
                                  QStringLiteral("Checked"),  QStringLiteral("Unchecked"), QStringLiteral("Empty"),
                                  QStringLiteral("Filled"),   QStringLiteral("Unique")};

class ClickableLabel : public QLabel {
public:
    using QLabel::QLabel;
    std::function<void()> clicked;

protected:
    void mouseReleaseEvent(QMouseEvent *event) override
    {
        if (event->button() == Qt::LeftButton && clicked)
            clicked();
        QLabel::mouseReleaseEvent(event);
    }
};

} // namespace

BaseView::BaseView(QWidget *parent)
    : QWidget(parent)
{
    auto *layout = new QVBoxLayout(this);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(0);

    auto *bar = new QWidget(this);
    auto *barLayout = new QHBoxLayout(bar);
    barLayout->setContentsMargins(8, 4, 8, 4);
    m_views = new QComboBox(bar);
    m_views->setObjectName(QStringLiteral("views"));
    m_views->setSizeAdjustPolicy(QComboBox::AdjustToContents);
    auto *addView = new QToolButton(bar);
    addView->setText(QStringLiteral("+"));
    addView->setToolTip(tr("Add View"));
    addView->setAutoRaise(true);
    addView->setPopupMode(QToolButton::InstantPopup);
    auto *addMenu = new QMenu(addView);
    addMenu->addAction(tr("&Table"), this, [this] { this->addView(QStringLiteral("table")); });
    addMenu->addAction(tr("&Cards"), this, [this] { this->addView(QStringLiteral("cards")); });
    addMenu->addAction(tr("&List"), this, [this] { this->addView(QStringLiteral("list")); });
    addView->setMenu(addMenu);
    m_count = new QLabel(bar);
    m_count->setForegroundRole(QPalette::PlaceholderText);
    m_properties = new QToolButton(bar);
    m_properties->setText(tr("Properties"));
    m_properties->setAutoRaise(true);
    connect(m_properties, &QToolButton::clicked, this, &BaseView::showPropertiesMenu);
    barLayout->addWidget(m_views);
    barLayout->addWidget(addView);
    barLayout->addSpacing(8);
    barLayout->addWidget(m_count);
    barLayout->addStretch(1);
    barLayout->addWidget(m_properties);
    layout->addWidget(bar);

    m_message = new QLabel(this);
    m_message->setWordWrap(true);
    m_message->setContentsMargins(12, 8, 12, 8);
    m_message->hide();
    layout->addWidget(m_message);

    m_stack = new QStackedWidget(this);
    m_table = new QTableWidget(m_stack);
    m_table->setObjectName(QStringLiteral("baseTable"));
    m_table->setFrameShape(QFrame::NoFrame);
    m_table->verticalHeader()->hide();
    m_table->horizontalHeader()->setStretchLastSection(true);
    m_table->horizontalHeader()->setSectionsMovable(true);
    m_table->horizontalHeader()->setContextMenuPolicy(Qt::CustomContextMenu);
    m_table->setSelectionBehavior(QAbstractItemView::SelectItems);
    m_table->setEditTriggers(QAbstractItemView::DoubleClicked | QAbstractItemView::EditKeyPressed);
    m_table->setWordWrap(false);
    m_cards = new QScrollArea(m_stack);
    m_cards->setWidgetResizable(true);
    m_cards->setFrameShape(QFrame::NoFrame);
    m_list = new QTextBrowser(m_stack);
    m_list->setObjectName(QStringLiteral("baseList"));
    m_list->setFrameShape(QFrame::NoFrame);
    m_list->setOpenLinks(false);
    connect(m_list, &QTextBrowser::anchorClicked, this, [this](const QUrl &url) {
        const QString path = pathOf(url.fragment().toInt());
        if (!path.isEmpty())
            emit openFileRequested(path);
    });
    m_stack->addWidget(m_table);
    m_stack->addWidget(m_cards);
    m_stack->addWidget(m_list);
    layout->addWidget(m_stack, 1);

    connect(m_views, &QComboBox::activated, this, &BaseView::setCurrentView);
    connect(m_table->horizontalHeader(), &QHeaderView::customContextMenuRequested, this, [this](const QPoint &pos) {
        showHeaderMenu(m_table->horizontalHeader()->logicalIndexAt(pos), m_table->horizontalHeader()->mapToGlobal(pos));
    });
    connect(m_table->horizontalHeader(), &QHeaderView::sectionClicked, this, [this](int column) {
        if (column < 0 || size_t(column) >= m_result.columns.size())
            return;
        // A click sorts by the column; again, the other way.
        const QString id = qs(m_result.columns[size_t(column)].id);
        bool descending = false;
        if (json::Value *view = viewObject(); view) {
            const json::Value *sort = view->find(u"sort");
            if (sort && sort->type == json::Value::Type::Array && !sort->array.empty()) {
                const json::Value *property = sort->array[0].find(u"property");
                const json::Value *direction = sort->array[0].find(u"direction");
                if (property && bases::normalizedId(property->string) == us(id))
                    descending = !(direction && direction->string == u"DESC");
            }
        }
        sortBy(id, descending);
    });
    connect(m_table->horizontalHeader(), &QHeaderView::sectionMoved, this, [this](int, int, int) {
        if (m_filling)
            return;
        QStringList ids;
        for (int visual = 0; visual < m_table->columnCount(); ++visual) {
            const int logical = m_table->horizontalHeader()->logicalIndex(visual);
            if (logical >= 0 && size_t(logical) < m_result.columns.size())
                ids << qs(m_result.columns[size_t(logical)].id);
        }
        QMetaObject::invokeMethod(this, [this, ids] { setColumns(ids); }, Qt::QueuedConnection);
    });
    connect(m_table, &QTableWidget::cellClicked, this, [this](int row, int column) {
        QTableWidgetItem *item = m_table->item(row, column);
        if (!item || !item->data(Qt::UserRole + 1).toBool())
            return;
        const QString path = item->data(Qt::UserRole).toString();
        if (!path.isEmpty())
            emit openFileRequested(path);
    });
    connect(m_table, &QTableWidget::itemChanged, this, [this](QTableWidgetItem *item) {
        if (m_filling)
            return;
        const QString path = item->data(Qt::UserRole).toString();
        const QString key = item->data(Qt::UserRole + 2).toString();
        if (path.isEmpty() || key.isEmpty())
            return;
        const bool checkbox = item->flags() & Qt::ItemIsUserCheckable;
        const QString value = checkbox ? (item->checkState() == Qt::Checked ? QStringLiteral("true") : QStringLiteral("false"))
                                       : item->text();
        emit propertyEdited(path, key, value, item->data(Qt::UserRole + 3).toBool());
    });
}

bool BaseView::setSource(const QString &yaml, QString *error)
{
    if (yaml == m_source && m_base.type != json::Value::Type::Null)
        return true;
    std::u16string message;
    const auto parsed = yaml::parse(us(yaml), &message);
    if (!parsed || (parsed->type != json::Value::Type::Object && parsed->type != json::Value::Type::Null)) {
        if (error)
            *error = parsed ? tr("not a set of \"key: value\" settings") : qs(message);
        return false;
    }
    m_base = parsed->type == json::Value::Type::Null ? object() : *parsed;
    m_source = yaml;
    const std::vector<std::u16string> names = bases::viewNames(m_base);
    m_view = std::clamp(m_view, 0, int(names.size()) - 1);
    refresh();
    return true;
}

void BaseView::setContext(std::shared_ptr<const bases::Context> context, const QString &root)
{
    m_context = std::move(context);
    m_root = root;
    refresh();
}

void BaseView::setCurrentView(int view)
{
    m_view = std::clamp(view, 0, int(bases::viewNames(m_base).size()) - 1);
    refresh();
}

QString BaseView::pathOf(int file) const
{
    if (!m_context || file < 0 || size_t(file) >= m_context->files.size())
        return {};
    return BaseData::absolutePath(m_root, m_context->files[size_t(file)].path);
}

void BaseView::refresh()
{
    {
        const QSignalBlocker blocker(m_views);
        m_views->clear();
        for (const std::u16string &name : bases::viewNames(m_base))
            m_views->addItem(qs(name));
        m_views->setCurrentIndex(m_view);
    }
    if (!m_context) {
        m_message->setText(tr("Open a folder to see its notes here: a base lists the files of the open folder."));
        m_message->show();
        m_result = bases::ViewResult();
        m_table->clear();
        m_table->setRowCount(0);
        m_table->setColumnCount(0);
        m_count->clear();
        return;
    }
    m_result = bases::run(m_base, m_view, *m_context);
    m_message->setVisible(!m_result.error.empty());
    m_message->setText(qs(m_result.error));
    m_count->setText(tr("%n result(s)", nullptr, m_result.total));
    if (m_result.type == u"cards") {
        fillCards();
        m_stack->setCurrentWidget(m_cards);
    } else if (m_result.type == u"list") {
        fillList();
        m_stack->setCurrentWidget(m_list);
    } else {
        fillTable();
        m_stack->setCurrentWidget(m_table);
    }
}

void BaseView::fillTable()
{
    m_filling = true;
    const QPalette palette = this->palette();
    const auto &columns = m_result.columns;
    m_table->clear();
    m_table->setColumnCount(int(columns.size()));
    QStringList labels;
    for (const bases::Column &column : columns)
        labels << qs(column.label);
    m_table->setHorizontalHeaderLabels(labels);
    const bool grouped = m_result.groups.size() > 1 || (!m_result.groups.empty() && m_result.groups[0].key.type != bases::Value::Type::Null);
    int rows = 0;
    for (const bases::Group &group : m_result.groups)
        rows += int(group.rows.size()) + (grouped ? 1 : 0);
    const bool summaries = std::any_of(m_result.summaries.begin(), m_result.summaries.end(), [](const auto &s) { return !s.empty(); });
    m_table->setRowCount(rows + (summaries ? 1 : 0));
    m_table->clearSpans();
    int r = 0;
    QFont bold = font();
    bold.setBold(true);
    for (const bases::Group &group : m_result.groups) {
        if (grouped) {
            auto *header = new QTableWidgetItem(qs(bases::display(group.key, *m_context)).isEmpty()
                                                    ? tr("(empty)")
                                                    : qs(bases::display(group.key, *m_context)));
            header->setFont(bold);
            header->setFlags(Qt::ItemIsEnabled);
            header->setBackground(palette.color(QPalette::AlternateBase));
            m_table->setItem(r, 0, header);
            if (columns.size() > 1)
                m_table->setSpan(r, 0, 1, int(columns.size()));
            ++r;
        }
        for (const bases::Row &row : group.rows) {
            const QString path = pathOf(row.file);
            for (size_t c = 0; c < columns.size(); ++c) {
                const bases::Value &value = row.cells[c];
                const QString id = qs(columns[c].id);
                auto *item = new QTableWidgetItem;
                item->setData(Qt::UserRole, path);
                Qt::ItemFlags flags = Qt::ItemIsEnabled | Qt::ItemIsSelectable;
                const bool noteProperty = id.startsWith(QStringLiteral("note.")) && MarkdownEditor::isMarkdownFile(path);
                if (value.type == bases::Value::Type::Bool && noteProperty) {
                    flags |= Qt::ItemIsUserCheckable;
                    item->setCheckState(value.boolean ? Qt::Checked : Qt::Unchecked);
                } else {
                    // Notes' names show as links do in Obsidian: without ".md".
                    const bool noteName = id == u"file.name" && MarkdownEditor::isMarkdownFile(path);
                    item->setText(noteName ? qs(m_context->files[size_t(row.file)].basename) : qs(bases::display(value, *m_context)));
                    if (noteProperty)
                        flags |= Qt::ItemIsEditable;
                }
                if (noteProperty) {
                    item->setData(Qt::UserRole + 2, id.mid(5));
                    item->setData(Qt::UserRole + 3, value.type == bases::Value::Type::List);
                }
                if (id == u"file.name" || id == u"file.basename" || value.type == bases::Value::Type::File) {
                    item->setForeground(palette.color(QPalette::Link));
                    QFont link = font();
                    link.setUnderline(true);
                    item->setFont(link);
                    item->setData(Qt::UserRole + 1, true); // a click opens the file
                    item->setToolTip(path);
                }
                if (value.isError()) {
                    item->setForeground(QColor(0xd0, 0x40, 0x40));
                    item->setToolTip(qs(value.text));
                }
                if (value.type == bases::Value::Type::Number)
                    item->setTextAlignment(Qt::AlignRight | Qt::AlignVCenter);
                item->setFlags(flags);
                m_table->setItem(r, int(c), item);
            }
            ++r;
        }
    }
    if (summaries) {
        for (size_t c = 0; c < columns.size(); ++c) {
            auto *item = new QTableWidgetItem(qs(m_result.summaries[c]));
            item->setFlags(Qt::ItemIsEnabled);
            item->setFont(bold);
            item->setForeground(palette.color(QPalette::PlaceholderText));
            m_table->setItem(r, int(c), item);
        }
    }
    m_table->resizeColumnsToContents();
    for (int c = 0; c < m_table->columnCount(); ++c)
        m_table->setColumnWidth(c, std::clamp(m_table->columnWidth(c) + 16, 80, 360));
    m_filling = false;
}

void BaseView::fillCards()
{
    auto *content = new QWidget;
    auto *flow = new FlowLayout(content, 10);
    content->setLayout(flow);
    flow->setContentsMargins(12, 12, 12, 12);
    const QPalette palette = this->palette();
    for (const bases::Group &group : m_result.groups) {
        for (const bases::Row &row : group.rows) {
            const QString path = pathOf(row.file);
            auto *card = new QFrame(content);
            card->setObjectName(QStringLiteral("baseCard"));
            card->setFrameShape(QFrame::StyledPanel);
            card->setFixedWidth(220);
            card->setAutoFillBackground(true);
            card->setBackgroundRole(QPalette::Base);
            auto *lines = new QVBoxLayout(card);
            lines->setContentsMargins(10, 8, 10, 10);
            lines->setSpacing(3);
            // A cover image from the view's image property.
            if (!m_result.imageProperty.empty() && m_context) {
                bases::Context const &c = *m_context;
                const auto cell = std::find_if(m_result.columns.begin(), m_result.columns.end(),
                                               [&](const bases::Column &column) { return column.id == m_result.imageProperty; });
                bases::Value image = cell != m_result.columns.end() ? row.cells[size_t(cell - m_result.columns.begin())]
                                                                     : bases::evaluate(m_result.imageProperty.substr(m_result.imageProperty.find(u'.') + 1), m_base, row.file, c);
                int target = image.file;
                if (target < 0 && image.type == bases::Value::Type::String && c.resolve)
                    target = c.resolve(image.text, row.file);
                const QString imagePath = pathOf(target);
                if (!imagePath.isEmpty() && !QImageReader::imageFormat(imagePath).isEmpty()) {
                    QImageReader reader(imagePath);
                    reader.setScaledSize(reader.size().scaled(200, 140, Qt::KeepAspectRatioByExpanding));
                    auto *picture = new QLabel(card);
                    picture->setPixmap(QPixmap::fromImage(reader.read()).copy(0, 0, 200, 120));
                    lines->addWidget(picture);
                }
            }
            auto *title = new ClickableLabel(qs(m_context->files[size_t(row.file)].basename), card);
            QFont bold = font();
            bold.setBold(true);
            title->setFont(bold);
            title->setCursor(Qt::PointingHandCursor);
            title->setToolTip(path);
            title->clicked = [this, path] { emit openFileRequested(path); };
            lines->addWidget(title);
            for (size_t c = 0; c < m_result.columns.size(); ++c) {
                const QString id = qs(m_result.columns[c].id);
                if (id == u"file.name" || id == u"file.basename")
                    continue;
                const QString text = qs(bases::display(row.cells[c], *m_context));
                if (text.isEmpty())
                    continue;
                auto *label = new QLabel(QStringLiteral("<span style='color:%1'>%2</span> %3")
                                             .arg(palette.color(QPalette::PlaceholderText).name(),
                                                  qs(m_result.columns[c].label).toHtmlEscaped(), text.toHtmlEscaped()),
                                         card);
                label->setWordWrap(true);
                lines->addWidget(label);
            }
            lines->addStretch(1);
            flow->addWidget(card);
        }
    }
    m_cards->setWidget(content);
}

const json::Value *BaseView::viewOption(std::u16string_view key) const
{
    const json::Value *views = m_base.find(u"views");
    if (!views || views->type != json::Value::Type::Array || m_view < 0 || size_t(m_view) >= views->array.size())
        return nullptr;
    return views->array[size_t(m_view)].find(key);
}

// Obsidian's list view: each file a list item, its properties in the view's order, empty ones left out. Either on
// one line joined by the separator, or (indentProperties) the first on the item and the rest nested under it.
void BaseView::fillList()
{
    const json::Value *markers = viewOption(u"markers");
    const QString marker = markers && markers->type == json::Value::Type::String
                                   && (markers->string == u"number" || markers->string == u"none")
                               ? qs(markers->string)
                               : QStringLiteral("bullet");
    const json::Value *indentOption = viewOption(u"indentProperties");
    const bool indent = indentOption && (indentOption->boolean || indentOption->string == u"true");
    const json::Value *separatorOption = viewOption(u"separator");
    const QString separator = separatorOption && separatorOption->type == json::Value::Type::String && !separatorOption->string.empty()
                                  ? qs(separatorOption->string)
                                  : QStringLiteral(", ");
    const QString muted = palette().color(QPalette::PlaceholderText).name();
    const bool grouped = m_result.groups.size() > 1 || (!m_result.groups.empty() && m_result.groups[0].key.type != bases::Value::Type::Null);
    QString html;
    for (const bases::Group &group : m_result.groups) {
        if (grouped) {
            const QString key = qs(bases::display(group.key, *m_context));
            html += QStringLiteral("<h4>%1</h4>").arg((key.isEmpty() ? tr("(empty)") : key).toHtmlEscaped());
        }
        html += marker == u"number" ? QStringLiteral("<ol>") : marker == u"bullet" ? QStringLiteral("<ul>") : QStringLiteral("<div>");
        for (const bases::Row &row : group.rows) {
            QStringList cells;
            for (size_t c = 0; c < m_result.columns.size(); ++c) {
                const bases::Value &value = row.cells[c];
                const std::u16string &id = m_result.columns[c].id;
                // A note's name without ".md", as in the table.
                const bool noteName = id == u"file.name" && MarkdownEditor::isMarkdownFile(pathOf(row.file));
                const QString text = noteName ? qs(m_context->files[size_t(row.file)].basename) : qs(bases::display(value, *m_context));
                if (text.isEmpty()) {
                    if (c == 0 && indent)
                        break; // Obsidian leaves out an item whose first property is empty
                    continue;
                }
                // Files and links open their file.
                int target = value.type == bases::Value::Type::File || value.type == bases::Value::Type::Link ? value.file : -1;
                if (id == u"file.name" || id == u"file.basename" || id == u"file.path")
                    target = row.file;
                cells << (target >= 0 ? QStringLiteral("<a href='#%1'>%2</a>").arg(target).arg(text.toHtmlEscaped())
                                      : text.toHtmlEscaped());
            }
            if (cells.isEmpty())
                continue;
            const QString open = marker == u"none" ? QStringLiteral("<p style='margin:2px 0'>") : QStringLiteral("<li>");
            const QString close = marker == u"none" ? QStringLiteral("</p>") : QStringLiteral("</li>");
            if (indent) {
                html += open + cells.first();
                if (cells.size() > 1)
                    html += QStringLiteral("<ul type='circle'><li>") + cells.mid(1).join(QStringLiteral("</li><li>")) + QStringLiteral("</li></ul>");
                html += close;
            } else {
                html += open + cells.join(QStringLiteral("<span style='color:%1'>%2</span>").arg(muted, separator.toHtmlEscaped())) + close;
            }
        }
        html += marker == u"number" ? QStringLiteral("</ol>") : marker == u"bullet" ? QStringLiteral("</ul>") : QStringLiteral("</div>");
    }
    m_list->setHtml(html);
}

// --- Editing the base ---

json::Value *BaseView::viewObject()
{
    json::Value &views = entry(m_base, u"views", array());
    if (views.type != json::Value::Type::Array)
        views = array();
    if (views.array.empty()) {
        json::Value view = object();
        view.object.emplace_back(u"type", str(QStringLiteral("table")));
        view.object.emplace_back(u"name", str(QStringLiteral("Table")));
        views.array.push_back(std::move(view));
    }
    const size_t index = size_t(std::clamp(m_view, 0, int(views.array.size()) - 1));
    if (views.array[index].type != json::Value::Type::Object)
        views.array[index] = object();
    return &views.array[index];
}

void BaseView::commit()
{
    m_source = qs(yaml::write(m_base));
    refresh();
    emit changed(m_source);
}

QStringList BaseView::columnIds() const
{
    QStringList ids;
    for (const bases::Column &column : m_result.columns)
        ids << qs(column.id);
    return ids;
}

void BaseView::sortBy(const QString &id, bool descending)
{
    json::Value *view = viewObject();
    json::Value &sort = entry(*view, u"sort", array());
    if (sort.type != json::Value::Type::Array)
        sort = array();
    std::erase_if(sort.array, [&](const json::Value &e) {
        const json::Value *property = e.find(u"property");
        return property && bases::normalizedId(property->string) == bases::normalizedId(us(id));
    });
    json::Value key = object();
    key.object.emplace_back(u"property", str(written(id)));
    key.object.emplace_back(u"direction", str(descending ? QStringLiteral("DESC") : QStringLiteral("ASC")));
    sort.array.insert(sort.array.begin(), std::move(key));
    commit();
}

void BaseView::setColumns(const QStringList &ids)
{
    json::Value *view = viewObject();
    json::Value &order = entry(*view, u"order", array());
    order = array();
    for (const QString &id : ids)
        order.array.push_back(str(written(id)));
    commit();
}

void BaseView::setSummary(const QString &id, const QString &kind)
{
    json::Value *view = viewObject();
    json::Value &summaries = entry(*view, u"summaries", object());
    std::erase_if(summaries.object, [&](const auto &e) { return bases::normalizedId(e.first) == bases::normalizedId(us(id)); });
    if (!kind.isEmpty())
        summaries.object.emplace_back(us(written(id)), str(kind));
    if (summaries.object.empty())
        removeEntry(*view, u"summaries");
    commit();
}

void BaseView::setGroupBy(const QString &id)
{
    json::Value *view = viewObject();
    if (id.isEmpty()) {
        removeEntry(*view, u"groupBy");
    } else {
        json::Value group = object();
        group.object.emplace_back(u"property", str(written(id)));
        group.object.emplace_back(u"direction", str(QStringLiteral("ASC")));
        entry(*view, u"groupBy", object()) = std::move(group);
    }
    commit();
}

void BaseView::addView(const QString &type)
{
    viewObject(); // a base without views gets its implicit table first
    json::Value &views = entry(m_base, u"views", array());
    json::Value view = object();
    view.object.emplace_back(u"type", str(type));
    const QString name = type == u"cards" ? tr("Cards") : type == u"list" ? tr("List") : tr("Table");
    QString unique = name;
    const std::vector<std::u16string> names = bases::viewNames(m_base);
    for (int n = 2; std::find(names.begin(), names.end(), us(unique)) != names.end(); ++n)
        unique = name + u' ' + QString::number(n);
    view.object.emplace_back(u"name", str(unique));
    views.array.push_back(std::move(view));
    m_view = int(views.array.size()) - 1;
    commit();
}

// --- Menus ---

QStringList BaseView::availableProperties() const
{
    QStringList ids = {QStringLiteral("file.name"),  QStringLiteral("file.basename"), QStringLiteral("file.path"),
                       QStringLiteral("file.folder"), QStringLiteral("file.ext"),     QStringLiteral("file.size"),
                       QStringLiteral("file.ctime"), QStringLiteral("file.mtime"),    QStringLiteral("file.tags"),
                       QStringLiteral("file.links"), QStringLiteral("file.backlinks")};
    if (m_context) {
        QStringList notes;
        for (const bases::File &f : m_context->files) {
            for (const auto &[key, value] : f.properties) {
                const QString id = QStringLiteral("note.") + qs(key);
                if (!notes.contains(id))
                    notes << id;
            }
        }
        notes.sort(Qt::CaseInsensitive);
        ids += notes;
    }
    if (const json::Value *formulas = m_base.find(u"formulas"); formulas && formulas->type == json::Value::Type::Object) {
        for (const auto &[key, value] : formulas->object)
            ids << QStringLiteral("formula.") + qs(key);
    }
    return ids;
}

void BaseView::showPropertiesMenu()
{
    QMenu menu(this);
    const QStringList shown = columnIds();
    for (const QString &id : availableProperties()) {
        QAction *action = menu.addAction(id);
        action->setCheckable(true);
        action->setChecked(shown.contains(id));
        connect(action, &QAction::toggled, this, [this, id](bool on) {
            QStringList ids = columnIds();
            if (on && !ids.contains(id))
                ids << id;
            else if (!on)
                ids.removeAll(id);
            setColumns(ids);
        });
    }
    menu.exec(m_properties->mapToGlobal(QPoint(0, m_properties->height())));
}

void BaseView::showHeaderMenu(int column, const QPoint &globalPos)
{
    if (column < 0 || size_t(column) >= m_result.columns.size())
        return;
    const QString id = qs(m_result.columns[size_t(column)].id);
    QMenu menu(this);
    menu.addAction(tr("&Hide Column"), this, [this, id] {
        QStringList ids = columnIds();
        ids.removeAll(id);
        setColumns(ids);
    });
    QMenu *summarize = menu.addMenu(tr("&Summarize"));
    summarize->addAction(tr("&None"), this, [this, id] { setSummary(id, {}); });
    for (const QString &kind : summaryKinds)
        summarize->addAction(kind, this, [this, id, kind] { setSummary(id, kind); });
    menu.addAction(tr("&Group by This Property"), this, [this, id] { setGroupBy(id); });
    const json::Value *views = m_base.find(u"views");
    const bool grouped = views && views->type == json::Value::Type::Array && size_t(m_view) < views->array.size()
        && views->array[size_t(m_view)].find(u"groupBy");
    if (grouped)
        menu.addAction(tr("&Ungroup"), this, [this] { setGroupBy({}); });
    menu.addSeparator();
    menu.addAction(tr("Sort &A → Z"), this, [this, id] { sortBy(id, false); });
    menu.addAction(tr("Sort &Z → A"), this, [this, id] { sortBy(id, true); });
    menu.exec(globalPos);
}
