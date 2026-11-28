#pragma once

#include "markdown/Frontmatter.h"

#include <QPointer>
#include <QWidget>
#include <functional>

class MarkdownEditor;
class NoteIndex;
class QLabel;
class QLineEdit;
class QScrollArea;
class QTimer;
class QToolButton;

// The values of a list property as pills, with a field after them to add more. Double-click (or Edit in a
// pill's menu) moves a value back into the field; it returns to its place when the field is committed.
class PillEdit : public QWidget {
    Q_OBJECT

public:
    PillEdit(const QStringList &items, bool tags, QWidget *parent = nullptr);

    QStringList items() const { return m_items; }
    QLineEdit *input() const { return m_input; }
    void setCompletions(const QStringList &words);
    void add(const QString &text);
    void remove(int index);
    void edit(int index);

signals:
    void changed(const QStringList &items);

protected:
    bool eventFilter(QObject *watched, QEvent *event) override;

private:
    void showPills();

    QStringList m_items;
    bool m_tags;
    int m_editing = -1; // where the value being edited goes back
    QLineEdit *m_input;
    QList<QWidget *> m_pills;
};

// Obsidian's "File properties": the current note's front matter as typed fields (text, list, number, checkbox,
// date, date & time, tags). A change rewrites only the property it touches, through the editor, one undo step
// each; what the editor shows is re-read after every edit there (debounced).
// Fields are named for tests: "type:<key>", "key:<key>", "value:<key>", "new" (a new row's name), "add".
class FilePropertiesPanel : public QWidget {
    Q_OBJECT

public:
    explicit FilePropertiesPanel(NoteIndex *index, QWidget *parent = nullptr);

    void setEditor(MarkdownEditor *editor); // null or a plain-text file: nothing to edit
    // Without a key: a new row with its name focused. With one: its value focused, added first if missing.
    void addProperty(const QString &key = {});
    void clearProperties();
    void sortProperties(bool descending);
    void changeType(const QString &key, md::PropertyType type);
    void removeProperty(const QString &key);
    void rebuild();

signals:
    void statusMessage(const QString &message);

protected:
    void showEvent(QShowEvent *event) override;

private:
    using Change = std::function<std::u16string(std::u16string_view)>;
    void apply(const QPointer<MarkdownEditor> &editor, const Change &change);
    void setValues(const QPointer<MarkdownEditor> &editor, const QString &key, const QStringList &values,
                   md::PropertyType type);
    QWidget *valueEditor(const md::FrontmatterProperty &property, md::PropertyType type, QWidget *parent);
    void showTypeMenu(QToolButton *button, const QString &key);
    void showMoreMenu();
    void rebuildSoon(bool force = false);
    md::Frontmatter current() const;
    void updateCompletions();

    NoteIndex *m_index;
    QPointer<MarkdownEditor> m_editor;
    QList<QMetaObject::Connection> m_connections;
    QScrollArea *m_scroll;
    QPointer<QWidget> m_rows;
    QLabel *m_message;
    QToolButton *m_more;
    QTimer *m_timer;
    QString m_signature;
    bool m_force = false;
    bool m_pending = false;          // a new row without a name yet
    QString m_focusKey, m_focusRole; // what to focus after the next rebuild
    std::pair<QString, QString> m_renamed;
    bool m_completionsDirty = true;
    QStringList m_keys, m_tags; // from the open folder, for completion
};
