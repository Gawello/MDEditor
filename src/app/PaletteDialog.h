#pragma once

#include <QDialog>
#include <QList>

#include <functional>
#include <optional>

class QLabel;
class QLineEdit;
class QListWidget;
class QMenu;

// Obsidian's quick switcher and command palette: a search field over a list, at the top of the window.
// Typing filters fuzzily; Enter runs the selected item after the dialog has closed.
class PaletteDialog : public QDialog {
    Q_OBJECT

public:
    struct Item {
        QString text;
        QString detail;   // dimmed after the text (a folder, a menu path)
        QString shortcut; // right-aligned
        std::function<void()> run;
    };
    // Offered below the matches for what's typed, e.g. "Create note …"; also run by Shift+Enter.
    using Fallback = std::function<std::optional<Item>(const QString &query)>;

    PaletteDialog(QWidget *window, const QString &placeholder, const QString &hint = {});

    void setItems(QList<Item> items);
    void setFallback(Fallback fallback) { m_fallback = std::move(fallback); }
    // Other items for some queries (the switcher's "Note#heading"): the items, and the part of the query that
    // filters them. Returning nothing keeps the usual items.
    using Scope = std::function<std::optional<std::pair<QList<Item>, QString>>(const QString &query)>;
    void setScope(Scope scope) { m_scope = std::move(scope); }
    // Right-click on an item: entries for it (the command palette's Pin Command).
    using ContextMenu = std::function<void(QMenu *menu, const Item &item)>;
    void setContextMenu(ContextMenu contextMenu) { m_contextMenu = std::move(contextMenu); }
    // Shows the dialog and runs the chosen item; false if nothing was chosen.
    bool choose();

    // Fuzzy match: every character of `query` in order (case-insensitive). Higher is better; -1: no match.
    static int score(const QString &query, const QString &text);

    QLineEdit *searchField() const { return m_search; }
    QListWidget *list() const { return m_list; }

protected:
    bool eventFilter(QObject *watched, QEvent *event) override;

private:
    void filter();
    void accept() override;

    QLineEdit *m_search;
    QListWidget *m_list;
    QLabel *m_hint;
    QList<Item> m_items;
    QList<Item> m_shown;
    Fallback m_fallback;
    Scope m_scope;
    ContextMenu m_contextMenu;
    int m_chosen = -1;
};
