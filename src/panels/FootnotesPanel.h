#pragma once

#include <QPointer>
#include <QWidget>

class MarkdownEditor;
class QLabel;
class QTimer;
class QTreeWidget;

// Obsidian's Footnotes view: the current note's footnotes with their text; a click goes to the first reference
// (or the definition when there's none), the items below a footnote to each reference and to the definition.
class FootnotesPanel : public QWidget {
    Q_OBJECT

public:
    explicit FootnotesPanel(QWidget *parent = nullptr);

    void setEditor(MarkdownEditor *editor); // null or a plain-text file: empty
    QTreeWidget *tree() const { return m_tree; }
    void rebuild();

protected:
    void showEvent(QShowEvent *event) override;

private:
    QPointer<MarkdownEditor> m_editor;
    QTreeWidget *m_tree;
    QLabel *m_empty;
    QTimer *m_timer;
    QList<QMetaObject::Connection> m_connections;
};
