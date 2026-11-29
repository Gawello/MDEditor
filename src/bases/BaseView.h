#pragma once

#include "markdown/BaseQuery.h"
#include "markdown/JsonCanvas.h"

#include <QWidget>

#include <memory>

class QComboBox;
class QLabel;
class QScrollArea;
class QStackedWidget;
class QTableWidget;
class QToolButton;

// Obsidian's Bases: a .base file shown as its views (tables and cards) of the open folder's files. The YAML is
// the source of truth, like a canvas's JSON: changes made here (sorting, columns, summaries, grouping, a new
// view) rewrite it and emit `changed`; setSource() shows whatever it says. Property cells of notes are editable:
// the edit goes to the note (`propertyEdited`).
class BaseView : public QWidget {
    Q_OBJECT

public:
    explicit BaseView(QWidget *parent = nullptr);

    bool setSource(const QString &yaml, QString *error = nullptr);
    QString source() const { return m_source; }
    // The files to show, and the folder their paths start at. Null: no folder is open.
    void setContext(std::shared_ptr<const bases::Context> context, const QString &root);
    bool hasContext() const { return m_context != nullptr; }

    int currentView() const { return m_view; }
    void setCurrentView(int view);
    const bases::ViewResult &result() const { return m_result; }
    QTableWidget *table() const { return m_table; } // tests

    // Edits of the base; each emits `changed` once.
    void sortBy(const QString &id, bool descending); // first key, like Obsidian's column menu
    void setColumns(const QStringList &ids);
    void setSummary(const QString &id, const QString &kind); // empty: none
    void setGroupBy(const QString &id);                      // empty: no groups
    void addView(const QString &type);                      // "table" or "cards"

signals:
    void changed(const QString &yaml);
    void openFileRequested(const QString &path);
    void propertyEdited(const QString &path, const QString &key, const QString &value, bool list);
    void statusMessage(const QString &message);

private:
    void refresh();
    void fillTable();
    void fillList();
    const json::Value *viewOption(std::u16string_view key) const;
    void fillCards();
    void commit();
    json::Value *viewObject(); // the current view's settings, created if the file has none
    QStringList columnIds() const;
    QStringList availableProperties() const;
    void showHeaderMenu(int column, const QPoint &globalPos);
    void showPropertiesMenu();
    QString pathOf(int file) const;

    json::Value m_base;
    QString m_source;
    QString m_root;
    std::shared_ptr<const bases::Context> m_context;
    bases::ViewResult m_result;
    int m_view = 0;
    bool m_filling = false;

    QComboBox *m_views;
    QLabel *m_count;
    QToolButton *m_properties;
    QLabel *m_message;
    QStackedWidget *m_stack;
    QTableWidget *m_table;
    QScrollArea *m_cards;
    class QTextBrowser *m_list;
};
