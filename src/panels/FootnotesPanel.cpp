#include "panels/FootnotesPanel.h"

#include "editor/MarkdownEditor.h"
#include "markdown/NoteScan.h"

#include <QLabel>
#include <QMenu>
#include <QTextBlock>
#include <QTimer>
#include <QTreeWidget>
#include <QVBoxLayout>

namespace {
constexpr int lineRole = Qt::UserRole;
constexpr int labelRole = Qt::UserRole + 1;
}

FootnotesPanel::FootnotesPanel(QWidget *parent)
    : QWidget(parent)
    , m_tree(new QTreeWidget(this))
    , m_empty(new QLabel(tr("No footnotes"), this))
    , m_timer(new QTimer(this))
{
    m_tree->setHeaderHidden(true);
    m_tree->setFrameShape(QFrame::NoFrame);
    m_tree->setIndentation(14);
    m_tree->setWordWrap(true);
    m_empty->setAlignment(Qt::AlignCenter);
    m_empty->setForegroundRole(QPalette::PlaceholderText);
    auto *layout = new QVBoxLayout(this);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->addWidget(m_tree);
    layout->addWidget(m_empty);
    layout->addStretch();
    m_timer->setSingleShot(true);
    m_timer->setInterval(300);
    connect(m_timer, &QTimer::timeout, this, &FootnotesPanel::rebuild);
    // Right-click a footnote: delete it, references and definition.
    m_tree->setContextMenuPolicy(Qt::CustomContextMenu);
    connect(m_tree, &QWidget::customContextMenuRequested, this, [this](const QPoint &pos) {
        QTreeWidgetItem *item = m_tree->itemAt(pos);
        while (item && item->parent())
            item = item->parent();
        if (!item || !m_editor)
            return;
        const QString label = item->data(0, labelRole).toString();
        QMenu menu(this);
        menu.addAction(tr("&Delete Footnote and References"), this, [this, label] {
            if (m_editor)
                m_editor->deleteFootnote(label);
        });
        menu.exec(m_tree->viewport()->mapToGlobal(pos));
    });
    connect(m_tree, &QTreeWidget::itemClicked, this, [this](QTreeWidgetItem *item) {
        const int line = item->data(0, lineRole).toInt();
        if (!m_editor || line < 0)
            return;
        const QTextBlock block = m_editor->document()->findBlockByNumber(line);
        if (!block.isValid())
            return;
        m_editor->setTextCursor(QTextCursor(block));
        m_editor->centerCursor();
        m_editor->setFocus();
    });
    rebuild();
}

void FootnotesPanel::setEditor(MarkdownEditor *editor)
{
    for (const auto &connection : std::as_const(m_connections))
        disconnect(connection);
    m_connections.clear();
    m_editor = editor;
    if (editor) {
        m_connections << connect(editor->document(), &QTextDocument::contentsChanged, m_timer, qOverload<>(&QTimer::start));
        m_connections << connect(editor, &MarkdownEditor::markdownModeChanged, this, &FootnotesPanel::rebuild);
    }
    rebuild();
}

void FootnotesPanel::showEvent(QShowEvent *event)
{
    QWidget::showEvent(event);
    rebuild();
}

void FootnotesPanel::rebuild()
{
    m_tree->clear();
    if (m_editor && m_editor->markdownMode() && isVisible()) {
        const QString text = m_editor->document()->toPlainText();
        const auto lineText = [this](int line) {
            return m_editor->document()->findBlockByNumber(line).text().trimmed();
        };
        for (const md::NoteFootnote &note : md::scanFootnotes(text.toStdU16String())) {
            const QString label = QString::fromStdU16String(note.label);
            const QString body = note.definitionLine < 0 ? tr("(no definition)") : QString::fromStdU16String(note.text);
            auto *item = new QTreeWidgetItem(m_tree, {QStringLiteral("[%1] %2").arg(label, body)});
            item->setData(0, lineRole, note.references.empty() ? note.definitionLine : note.references.front());
            item->setData(0, labelRole, label);
            item->setToolTip(0, body);
            if (note.references.empty())
                item->setForeground(0, palette().color(QPalette::PlaceholderText));
            for (const int line : note.references) {
                auto *reference = new QTreeWidgetItem(item, {tr("Line %1: %2").arg(line + 1).arg(lineText(line))});
                reference->setData(0, lineRole, line);
            }
            if (note.definitionLine >= 0) {
                auto *definition = new QTreeWidgetItem(item, {tr("Definition (line %1)").arg(note.definitionLine + 1)});
                definition->setData(0, lineRole, note.definitionLine);
                definition->setForeground(0, palette().color(QPalette::PlaceholderText));
            }
        }
    }
    m_tree->setVisible(m_tree->topLevelItemCount() > 0);
    m_empty->setVisible(m_tree->topLevelItemCount() == 0);
}
