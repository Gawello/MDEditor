#include "panels/FilePropertiesPanel.h"

#include "app/AppSettings.h"
#include "editor/LivePreviewHighlighter.h" // toView
#include "editor/MarkdownEditor.h"
#include "notes/NoteIndex.h"
#include "notes/PropertyTypes.h"
#include "panels/FlowLayout.h"

#include <QApplication>
#include <QCalendarWidget>
#include <QCheckBox>
#include <QClipboard>
#include <QCompleter>
#include <QDateTimeEdit>
#include <QGridLayout>
#include <QHBoxLayout>
#include <QKeyEvent>
#include <QLabel>
#include <QLineEdit>
#include <QMenu>
#include <QPushButton>
#include <QRegularExpressionValidator>
#include <QScrollArea>
#include <QSet>
#include <QTimer>
#include <QToolButton>
#include <QVBoxLayout>

namespace {

QString qs(const std::u16string &text)
{
    return QString::fromStdU16String(text);
}

std::u16string u16(const QString &text)
{
    return text.toStdU16String();
}

std::vector<std::u16string> u16(const QStringList &list)
{
    std::vector<std::u16string> result;
    for (const QString &item : list)
        result.push_back(item.toStdU16String());
    return result;
}

QStringList qsList(const std::vector<std::u16string> &values)
{
    QStringList result;
    for (const std::u16string &value : values)
        result << qs(value);
    return result;
}

// The empty value of the date editors (shown as "Empty").
const QDateTime &emptyDate()
{
    static const QDateTime &date = *new QDateTime(QDate(1900, 1, 1), QTime(0, 0));
    return date;
}

} // namespace

// --- PillEdit ---

PillEdit::PillEdit(const QStringList &items, bool tags, QWidget *parent)
    : QWidget(parent)
    , m_items(items)
    , m_tags(tags)
    , m_input(new QLineEdit(this))
{
    new FlowLayout(this, 3);
    m_input->setObjectName(QStringLiteral("input"));
    m_input->setPlaceholderText(tags ? tr("Add tag") : tr("Add value"));
    m_input->setFrame(false);
    m_input->setMinimumWidth(60);
    setFocusProxy(m_input);
    connect(m_input, &QLineEdit::returnPressed, this, [this] { add(m_input->text()); });
    connect(m_input, &QLineEdit::editingFinished, this, [this] {
        if (!m_input->text().trimmed().isEmpty())
            add(m_input->text());
    });
    // A comma ends a value, as in Obsidian.
    connect(m_input, &QLineEdit::textEdited, this, [this](const QString &text) {
        if (text.endsWith(u','))
            add(text.chopped(1));
    });
    showPills();
}

void PillEdit::setCompletions(const QStringList &words)
{
    auto *completer = new QCompleter(words, m_input);
    completer->setCaseSensitivity(Qt::CaseInsensitive);
    completer->setFilterMode(Qt::MatchContains);
    m_input->setCompleter(completer);
}

void PillEdit::add(const QString &text)
{
    QString value = text.trimmed();
    if (m_tags && value.startsWith(u'#'))
        value = value.mid(1);
    m_input->clear();
    const int at = m_editing;
    m_editing = -1;
    if (value.isEmpty() || m_items.contains(value)) {
        if (at >= 0)
            emit changed(m_items); // an edited value removed by emptying it
        return;
    }
    m_items.insert(at >= 0 ? std::min<qsizetype>(at, m_items.size()) : m_items.size(), value);
    showPills();
    emit changed(m_items);
}

void PillEdit::remove(int index)
{
    if (index < 0 || index >= m_items.size())
        return;
    m_items.removeAt(index);
    showPills();
    emit changed(m_items);
}

void PillEdit::edit(int index)
{
    if (index < 0 || index >= m_items.size())
        return;
    m_input->setText(m_items.takeAt(index));
    m_editing = index;
    showPills();
    m_input->setFocus();
    m_input->selectAll();
}

void PillEdit::showPills()
{
    qDeleteAll(m_pills);
    m_pills.clear();
    auto *flow = static_cast<FlowLayout *>(layout());
    flow->removeWidget(m_input);
    for (int i = 0; i < m_items.size(); ++i) {
        auto *pill = new QFrame(this);
        pill->setObjectName(QStringLiteral("pill"));
        pill->setProperty("index", i);
        pill->setStyleSheet(QStringLiteral("QFrame#pill { border: 1px solid palette(mid); border-radius: 9px;"
                                           " background: palette(alternate-base); }"));
        auto *row = new QHBoxLayout(pill);
        row->setContentsMargins(7, 1, 2, 1);
        row->setSpacing(2);
        auto *label = new QLabel((m_tags ? QStringLiteral("#") : QString()) + m_items[i], pill);
        row->addWidget(label);
        auto *close = new QToolButton(pill);
        close->setObjectName(QStringLiteral("remove"));
        close->setText(QStringLiteral("×"));
        close->setAutoRaise(true);
        close->setToolTip(tr("Remove"));
        close->setFocusPolicy(Qt::NoFocus);
        connect(close, &QToolButton::clicked, this, [this, i] {
            QMetaObject::invokeMethod(this, [this, i] { remove(i); }, Qt::QueuedConnection);
        });
        row->addWidget(close);
        pill->setContextMenuPolicy(Qt::CustomContextMenu);
        connect(pill, &QWidget::customContextMenuRequested, this, [this, pill, i](const QPoint &pos) {
            QMenu menu(this);
            menu.addAction(tr("&Edit"), this, [this, i] { QMetaObject::invokeMethod(this, [this, i] { edit(i); }, Qt::QueuedConnection); });
            menu.addAction(tr("&Copy"), this, [this, i] { QGuiApplication::clipboard()->setText(m_items.value(i)); });
            menu.addAction(tr("&Remove from List"), this,
                           [this, i] { QMetaObject::invokeMethod(this, [this, i] { remove(i); }, Qt::QueuedConnection); });
            menu.exec(pill->mapToGlobal(pos));
        });
        pill->installEventFilter(this);
        label->installEventFilter(this);
        flow->addWidget(pill);
        m_pills << pill;
    }
    flow->addWidget(m_input);
    updateGeometry();
}

bool PillEdit::eventFilter(QObject *watched, QEvent *event)
{
    if (event->type() == QEvent::MouseButtonDblClick) {
        auto *widget = qobject_cast<QWidget *>(watched);
        while (widget && widget->objectName() != u"pill")
            widget = widget->parentWidget();
        if (widget) {
            const int index = widget->property("index").toInt();
            QMetaObject::invokeMethod(this, [this, index] { edit(index); }, Qt::QueuedConnection);
            return true;
        }
    }
    return QWidget::eventFilter(watched, event);
}

// --- FilePropertiesPanel ---

FilePropertiesPanel::FilePropertiesPanel(NoteIndex *index, QWidget *parent)
    : QWidget(parent)
    , m_index(index)
    , m_scroll(new QScrollArea(this))
    , m_message(new QLabel(this))
    , m_more(new QToolButton(this))
    , m_timer(new QTimer(this))
{
    m_more->setText(QStringLiteral("⋯")); // ⋯
    m_more->setObjectName(QStringLiteral("more"));
    m_more->setAutoRaise(true);
    m_more->setToolTip(tr("More options"));
    connect(m_more, &QToolButton::clicked, this, &FilePropertiesPanel::showMoreMenu);
    auto *top = new QHBoxLayout;
    top->setContentsMargins(6, 0, 2, 0);
    top->addStretch();
    top->addWidget(m_more);

    m_message->setAlignment(Qt::AlignCenter);
    m_message->setWordWrap(true);
    m_message->setForegroundRole(QPalette::PlaceholderText);
    m_scroll->setWidgetResizable(true);
    m_scroll->setFrameShape(QFrame::NoFrame);
    m_scroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff); // the fields take the width there is
    auto *layout = new QVBoxLayout(this);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(2);
    layout->addLayout(top);
    layout->addWidget(m_message);
    layout->addWidget(m_scroll, 1);

    m_timer->setSingleShot(true);
    m_timer->setInterval(300);
    connect(m_timer, &QTimer::timeout, this, &FilePropertiesPanel::rebuild);
    connect(&AppSettings::instance(), &AppSettings::changed, this, [this](const QString &key) {
        if (key == QLatin1String(AppSettings::propertyTypesKey))
            rebuildSoon();
    });
    if (m_index)
        connect(m_index, &NoteIndex::changed, this, [this] { m_completionsDirty = true; });
    rebuild();
}

void FilePropertiesPanel::setEditor(MarkdownEditor *editor)
{
    if (editor == m_editor && editor)
        return;
    for (const auto &connection : std::as_const(m_connections))
        disconnect(connection);
    m_connections.clear();
    m_editor = editor;
    m_pending = false;
    if (editor) {
        m_connections << connect(editor->document(), &QTextDocument::contentsChanged, m_timer,
                                 qOverload<>(&QTimer::start));
        m_connections << connect(editor, &MarkdownEditor::markdownModeChanged, this, [this] { rebuildSoon(); });
    }
    rebuildSoon();
}

void FilePropertiesPanel::showEvent(QShowEvent *event)
{
    QWidget::showEvent(event);
    rebuildSoon(true); // not kept up to date while hidden
}

void FilePropertiesPanel::rebuildSoon(bool force)
{
    m_force = m_force || force;
    QMetaObject::invokeMethod(this, &FilePropertiesPanel::rebuild, Qt::QueuedConnection);
}

md::Frontmatter FilePropertiesPanel::current() const
{
    if (!m_editor || !m_editor->markdownMode())
        return {};
    const QString text = m_editor->markdown();
    return md::parseFrontmatter(toView(text));
}

void FilePropertiesPanel::updateCompletions()
{
    if (!m_completionsDirty || !m_index)
        return;
    m_completionsDirty = false;
    QSet<QString> keys;
    for (const auto &note : m_index->notes()) {
        for (const md::Property &property : note->scan.properties)
            keys.insert(qs(property.key));
    }
    m_keys = QStringList(keys.begin(), keys.end());
    m_keys.sort(Qt::CaseInsensitive);
    m_tags = m_index->tagCounts().keys();
    m_tags.sort(Qt::CaseInsensitive);
}

void FilePropertiesPanel::rebuild()
{
    if (!isVisible())
        return;
    QString message;
    md::Frontmatter frontmatter;
    if (!m_editor) {
        message = tr("No note is open.");
    } else if (!m_editor->markdownMode()) {
        message = tr("Properties are for Markdown notes.");
    } else {
        frontmatter = current();
        if (frontmatter.broken)
            message = tr("The front matter has no closing \"---\" line.");
    }
    const bool editable = !message.isEmpty() ? false : true;

    QString signature = QString::number(quintptr(m_editor.data())) + message + (m_pending ? u'+' : u'-');
    for (const md::FrontmatterProperty &property : frontmatter.properties) {
        signature += qs(property.key) + u'\x1f' + qsList(property.values).join(u'\x1e') + u'\x1f'
                     + QString::number(int(property.list) + 2 * int(property.quoted) + 4 * int(property.complex)) + u'\x1f'
                     + PropertyTypes::name(PropertyTypes::typeOf(property)) + u'\x1d';
    }
    if (signature == m_signature && !m_force)
        return;
    m_signature = signature;
    m_force = false;

    // What has the focus now gets it back in the new rows.
    if (m_focusKey.isEmpty() && m_rows) {
        for (QWidget *widget = QApplication::focusWidget(); widget && widget != m_rows; widget = widget->parentWidget()) {
            if (!m_rows->isAncestorOf(widget))
                break;
            if (widget->property("propertyKey").isValid()) {
                m_focusKey = widget->property("propertyKey").toString();
                m_focusRole = widget->property("role").toString();
                if (m_focusKey == m_renamed.first)
                    m_focusKey = m_renamed.second;
                break;
            }
        }
    }
    m_renamed = {};
    if (m_rows) {
        // Its fields must not commit anything while they go.
        for (QWidget *child : m_rows->findChildren<QWidget *>())
            child->blockSignals(true);
        m_scroll->takeWidget();
        m_rows->hide();
        m_rows->deleteLater();
    }

    if (editable && frontmatter.properties.empty() && !m_pending)
        message = tr("No properties");
    m_message->setText(message);
    m_message->setVisible(!message.isEmpty());
    m_more->setEnabled(editable);
    if (editable)
        updateCompletions();

    auto *rows = new QWidget;
    m_rows = rows;
    auto *grid = new QGridLayout(rows);
    grid->setContentsMargins(6, 4, 6, 4);
    grid->setHorizontalSpacing(4);
    grid->setVerticalSpacing(3);
    grid->setColumnStretch(2, 1);
    const int keyWidth = fontMetrics().horizontalAdvance(QLatin1Char('x')) * 10;
    const QPointer<MarkdownEditor> editor = m_editor;
    QWidget *toFocus = nullptr;
    int row = 0;
    for (const md::FrontmatterProperty &property : editable ? frontmatter.properties : std::vector<md::FrontmatterProperty>()) {
        const QString key = qs(property.key);
        const md::PropertyType type = PropertyTypes::typeOf(property);
        const bool fits = md::fits(type, property);

        auto *typeButton = new QToolButton(rows);
        typeButton->setObjectName(QStringLiteral("type:") + key);
        typeButton->setText(property.complex ? QStringLiteral("{}") : PropertyTypes::glyph(type));
        typeButton->setToolTip(property.complex ? tr("Nested values") : PropertyTypes::label(type));
        typeButton->setAutoRaise(true);
        typeButton->setFixedWidth(fontMetrics().horizontalAdvance(QStringLiteral("Aa")) + 14);
        typeButton->setProperty("propertyKey", key);
        typeButton->setProperty("role", QStringLiteral("type"));
        connect(typeButton, &QToolButton::clicked, this, [this, typeButton, key] { showTypeMenu(typeButton, key); });

        auto *keyEdit = new QLineEdit(key, rows);
        keyEdit->setObjectName(QStringLiteral("key:") + key);
        keyEdit->setFrame(false);
        keyEdit->setFixedWidth(keyWidth);
        keyEdit->setToolTip(key);
        keyEdit->setProperty("propertyKey", key);
        keyEdit->setProperty("role", QStringLiteral("key"));
        auto *keyCompleter = new QCompleter(m_keys, keyEdit);
        keyCompleter->setCaseSensitivity(Qt::CaseInsensitive);
        keyEdit->setCompleter(keyCompleter);
        connect(keyEdit, &QLineEdit::editingFinished, this, [this, keyEdit, key, editor] {
            const QString renamed = keyEdit->text().trimmed();
            if (renamed == key)
                return;
            if (renamed.isEmpty()) {
                keyEdit->setText(key);
                return;
            }
            if (current().find(u16(renamed))) {
                keyEdit->setText(key);
                emit statusMessage(tr("This note already has a property “%1”.").arg(renamed));
                return;
            }
            m_renamed = {key, renamed};
            apply(editor, [&](std::u16string_view text) { return md::renameProperty(text, u16(key), u16(renamed)); });
        });

        QWidget *value = valueEditor(property, type, rows);
        value->setObjectName(QStringLiteral("value:") + key);
        // Whatever width is left, however narrow the sidebar.
        value->setSizePolicy(QSizePolicy::Ignored, value->sizePolicy().verticalPolicy());
        value->setMinimumWidth(40);
        value->setProperty("propertyKey", key);
        value->setProperty("role", QStringLiteral("value"));
        if (!fits && !property.complex) {
            typeButton->setText(QStringLiteral("⚠")); // ⚠
            const QString warning = tr("The value isn't a valid %1 value; editing it here keeps what you type.")
                                        .arg(PropertyTypes::label(type).toLower());
            typeButton->setToolTip(warning);
            value->setToolTip(warning);
        }

        grid->addWidget(typeButton, row, 0, Qt::AlignTop);
        grid->addWidget(keyEdit, row, 1, Qt::AlignTop);
        grid->addWidget(value, row, 2);
        if (key == m_focusKey)
            toFocus = m_focusRole == u"key" ? static_cast<QWidget *>(keyEdit)
                      : m_focusRole == u"type" ? static_cast<QWidget *>(typeButton)
                                                : value;
        ++row;
    }
    if (editable && m_pending) {
        auto *typeButton = new QToolButton(rows);
        typeButton->setText(PropertyTypes::glyph(md::PropertyType::Text));
        typeButton->setAutoRaise(true);
        typeButton->setEnabled(false);
        auto *name = new QLineEdit(rows);
        name->setObjectName(QStringLiteral("new"));
        name->setPlaceholderText(tr("Property name"));
        name->setFixedWidth(keyWidth);
        auto *keyCompleter = new QCompleter(m_keys, name);
        keyCompleter->setCaseSensitivity(Qt::CaseInsensitive);
        name->setCompleter(keyCompleter);
        connect(name, &QLineEdit::editingFinished, this, [this, name, editor] {
            const QString key = name->text().trimmed();
            m_pending = false;
            if (key.isEmpty()) {
                rebuildSoon(true);
                return;
            }
            m_focusKey = key;
            m_focusRole = QStringLiteral("value");
            if (current().find(u16(key))) {
                emit statusMessage(tr("This note already has a property “%1”.").arg(key));
                rebuildSoon(true);
                return;
            }
            md::FrontmatterProperty blank;
            blank.key = u16(key);
            blank.values = {u""};
            const md::PropertyType type = PropertyTypes::typeOf(blank);
            setValues(editor, key, {}, type);
            rebuildSoon(true);
        });
        grid->addWidget(typeButton, row, 0, Qt::AlignTop);
        grid->addWidget(name, row, 1, 1, 2, Qt::AlignLeft);
        toFocus = name;
        ++row;
    }
    if (editable) {
        auto *add = new QPushButton(tr("+ Add property"), rows);
        add->setObjectName(QStringLiteral("add"));
        add->setFlat(true);
        connect(add, &QPushButton::clicked, this, [this] { addProperty(); });
        grid->addWidget(add, row, 0, 1, 3, Qt::AlignLeft);
        ++row;
    }
    grid->setRowStretch(row, 1);
    m_scroll->setWidget(rows);
    m_scroll->setVisible(editable);
    if (toFocus)
        toFocus->setFocus(Qt::OtherFocusReason);
    m_focusKey.clear();
    m_focusRole.clear();
}

QWidget *FilePropertiesPanel::valueEditor(const md::FrontmatterProperty &property, md::PropertyType type, QWidget *parent)
{
    const QString key = qs(property.key);
    const QPointer<MarkdownEditor> editor = m_editor;
    if (property.complex) {
        auto *label = new QLabel(qs(property.values.empty() ? std::u16string() : property.values[0]), parent);
        label->setWordWrap(true);
        label->setForegroundRole(QPalette::PlaceholderText);
        label->setToolTip(tr("Nested values: edit this property in the note."));
        return label;
    }
    const QStringList values = qsList(md::convertValues(type, property));
    if (md::isListType(type)) {
        auto *pills = new PillEdit(values, type == md::PropertyType::Tags, parent);
        if (type == md::PropertyType::Tags)
            pills->setCompletions(m_tags);
        connect(pills, &PillEdit::changed, this,
                [this, editor, key, type](const QStringList &items) { setValues(editor, key, items, type); });
        return pills;
    }
    const auto lineEdit = [&](const QString &text, md::PropertyType writeAs) {
        auto *edit = new QLineEdit(text, parent);
        edit->setPlaceholderText(tr("Empty"));
        connect(edit, &QLineEdit::editingFinished, this, [this, edit, editor, key, text, writeAs] {
            if (edit->text() != text)
                setValues(editor, key, {edit->text()}, writeAs);
        });
        return edit;
    };
    if (!md::fits(type, property)) // shown as written
        return lineEdit(qsList(property.values).join(QStringLiteral(", ")), type);
    const QString value = values.value(0);
    switch (type) {
    case md::PropertyType::Checkbox: {
        auto *box = new QCheckBox(parent);
        box->setChecked(value == u"true");
        connect(box, &QCheckBox::toggled, this, [this, editor, key, type](bool checked) {
            setValues(editor, key, {checked ? QStringLiteral("true") : QStringLiteral("false")}, type);
        });
        return box;
    }
    case md::PropertyType::Number: {
        QLineEdit *edit = lineEdit(value, type);
        edit->setValidator(new QRegularExpressionValidator(
            QRegularExpression(QStringLiteral(R"(^[-+]?(\d+\.?\d*|\.\d+)([eE][-+]?\d+)?$)")), edit));
        return edit;
    }
    case md::PropertyType::Date:
    case md::PropertyType::DateTime: {
        const bool withTime = type == md::PropertyType::DateTime;
        auto *edit = new QDateTimeEdit(parent);
        edit->setCalendarPopup(true);
        edit->setDisplayFormat(withTime ? QStringLiteral("yyyy-MM-dd HH:mm") : QStringLiteral("yyyy-MM-dd"));
        edit->setMinimumDateTime(emptyDate());
        edit->setSpecialValueText(tr("Empty")); // shown at the minimum
        QDateTime shown = withTime ? QDateTime::fromString(QString(value).replace(u' ', u'T').left(16), QStringLiteral("yyyy-MM-ddTHH:mm"))
                                   : QDateTime(QDate::fromString(value, QStringLiteral("yyyy-MM-dd")), QTime(0, 0));
        edit->setDateTime(shown.isValid() ? shown : emptyDate());
        const QPointer<QDateTimeEdit> guard(edit);
        const auto commit = [this, guard, editor, key, type, value, withTime] {
            if (!guard)
                return;
            const QDateTime date = guard->dateTime();
            const QString text =
                date == emptyDate() ? QString()
                                    : date.toString(withTime ? QStringLiteral("yyyy-MM-ddTHH:mm") : QStringLiteral("yyyy-MM-dd"));
            if (text != value)
                setValues(editor, key, {text}, type);
        };
        connect(edit, &QDateTimeEdit::editingFinished, this, commit);
        // A day picked in the calendar: after the editor has taken it.
        connect(edit->calendarWidget(), &QCalendarWidget::clicked, this,
                [this, commit] { QMetaObject::invokeMethod(this, commit, Qt::QueuedConnection); });
        return edit;
    }
    default:
        return lineEdit(value, md::PropertyType::Text);
    }
}

void FilePropertiesPanel::apply(const QPointer<MarkdownEditor> &editor, const Change &change)
{
    if (!editor)
        return;
    const QString text = editor->markdown();
    const QString updated = qs(change(toView(text)));
    if (updated != text)
        editor->applyText(updated);
    if (editor == m_editor)
        rebuildSoon();
}

void FilePropertiesPanel::setValues(const QPointer<MarkdownEditor> &editor, const QString &key, const QStringList &values,
                                    md::PropertyType type)
{
    const bool list = md::isListType(type);
    const bool typed = !list && type != md::PropertyType::Text;
    apply(editor, [&](std::u16string_view text) { return md::setProperty(text, u16(key), u16(values), list, typed); });
}

void FilePropertiesPanel::addProperty(const QString &key)
{
    if (!m_editor || !m_editor->markdownMode() || current().broken)
        return;
    if (key.isEmpty()) {
        m_pending = true;
        rebuildSoon(true);
        return;
    }
    if (!current().find(u16(key))) {
        md::FrontmatterProperty blank;
        blank.key = u16(key);
        blank.values = {u""};
        setValues(m_editor, key, {}, PropertyTypes::typeOf(blank));
    }
    m_focusKey = key;
    m_focusRole = QStringLiteral("value");
    rebuildSoon(true);
}

void FilePropertiesPanel::clearProperties()
{
    apply(m_editor, [](std::u16string_view text) { return md::clearProperties(text); });
}

void FilePropertiesPanel::sortProperties(bool descending)
{
    apply(m_editor, [descending](std::u16string_view text) { return md::sortProperties(text, descending); });
}

void FilePropertiesPanel::removeProperty(const QString &key)
{
    apply(m_editor, [&](std::u16string_view text) { return md::removeProperty(text, u16(key)); });
}

void FilePropertiesPanel::changeType(const QString &key, md::PropertyType type)
{
    PropertyTypes::assign(key, type);
    const md::Frontmatter frontmatter = current();
    if (const md::FrontmatterProperty *property = frontmatter.find(u16(key)); property && !property->complex) {
        // Converted where nothing is lost: a list and a single value into each other, dates; a value that
        // doesn't make a number (and the like) stays as written.
        const QStringList values = qsList(md::convertValues(type, *property));
        const bool emptied = values.size() == 1 && values[0].isEmpty();
        if (md::isListType(type) != property->list || (!md::fits(type, *property) && !emptied))
            setValues(m_editor, key, values, type);
    }
    m_focusKey = key;
    m_focusRole = QStringLiteral("type");
    rebuildSoon(true);
}

void FilePropertiesPanel::showTypeMenu(QToolButton *button, const QString &key)
{
    const md::Frontmatter frontmatter = current();
    const md::FrontmatterProperty *property = frontmatter.find(u16(key));
    if (!property)
        return;
    const md::PropertyType type = PropertyTypes::typeOf(*property);
    QMenu menu(this);
    QMenu *types = menu.addMenu(tr("Property &Type"));
    types->setEnabled(!property->complex);
    for (const md::PropertyType each : PropertyTypes::all) {
        QAction *action = types->addAction(PropertyTypes::label(each), this, [this, key, each] { changeType(key, each); });
        action->setCheckable(true);
        action->setChecked(each == type);
    }
    menu.addSeparator();
    const QPointer<MarkdownEditor> editor = m_editor;
    menu.addAction(tr("Cu&t"), this, [this, editor, key] {
        if (!editor)
            return;
        QGuiApplication::clipboard()->setText(qs(md::propertySource(toView(editor->markdown()), u16(key))));
        apply(editor, [&](std::u16string_view text) { return md::removeProperty(text, u16(key)); });
    });
    menu.addAction(tr("&Copy"), this, [editor, key] {
        if (editor)
            QGuiApplication::clipboard()->setText(qs(md::propertySource(toView(editor->markdown()), u16(key))));
    });
    menu.addAction(tr("&Paste"), this, [this, editor] {
        const QString yaml = QGuiApplication::clipboard()->text();
        apply(editor, [&](std::u16string_view text) { return md::pasteProperties(text, u16(yaml)); });
    })->setEnabled(!QGuiApplication::clipboard()->text().trimmed().isEmpty());
    menu.addSeparator();
    menu.addAction(tr("&Remove"), this, [this, key] { removeProperty(key); });
    menu.exec(button->mapToGlobal(QPoint(0, button->height())));
}

void FilePropertiesPanel::showMoreMenu()
{
    QMenu menu(this);
    menu.addAction(tr("&Add Property"), this, [this] { addProperty(); });
    QMenu *sort = menu.addMenu(tr("&Sort"));
    sort->addAction(tr("Name (A to Z)"), this, [this] { sortProperties(false); });
    sort->addAction(tr("Name (Z to A)"), this, [this] { sortProperties(true); });
    menu.addSeparator();
    menu.addAction(tr("&Clear File Properties"), this, [this] { clearProperties(); })->setEnabled(!current().properties.empty());
    menu.exec(m_more->mapToGlobal(QPoint(0, m_more->height())));
}
