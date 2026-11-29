#pragma once

#include <QPointer>
#include <QWidget>

class MarkdownEditor;
class QLabel;
class QLineEdit;
class QToolButton;
class QTimer;
class QTreeWidget;
class QTreeWidgetItem;

// The headings of the current note as a tree; a click moves the cursor there. Follows edits (debounced) and
// marks the section the cursor is in.
class OutlinePanel : public QWidget {
    Q_OBJECT

public:
    explicit OutlinePanel(QWidget *parent = nullptr);

    void setEditor(MarkdownEditor *editor); // null or a plain-text file: empty
    QTreeWidget *tree() const { return m_tree; }
    void rebuild();
    // Obsidian's outline toolbar: only headings containing `text` (and the ones above them); all collapsed or not.
    void setFilter(const QString &text);
    void setCollapsed(bool collapsed);

signals:
    void bookmarkRequested(const QString &heading);

protected:
    void showEvent(QShowEvent *event) override;

private:
    void markCurrent();
    void applyFilter();

    QPointer<MarkdownEditor> m_editor;
    QTreeWidget *m_tree;
    QLabel *m_empty;
    QTimer *m_timer;
    QLineEdit *m_filter;
    QToolButton *m_collapse;
    bool m_collapsed = false;
    QList<QMetaObject::Connection> m_connections;
};
