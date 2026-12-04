#pragma once

#include <QWidget>

class QLabel;
class QListWidget;

// The left sidebar's Favorites: files, folders, headings and searches the user bookmarked (Bookmarks), in groups.
// A click opens one; dragging reorders; right-click manages groups.
class BookmarksPanel : public QWidget {
    Q_OBJECT

public:
    explicit BookmarksPanel(QWidget *parent = nullptr);

    QListWidget *list() const { return m_list; }
    void setRoot(const QString &root) { m_root = root; } // for Copy Path → Relative to Folder

signals:
    void fileActivated(const QString &path);
    void folderActivated(const QString &path);
    void headingRequested(const QString &path, const QString &heading);
    void searchRequested(const QString &query);

protected:
    void changeEvent(QEvent *event) override;

private:
    void refresh();
    void showMenu(const QPoint &pos);
    void applyStyle();

    QListWidget *m_list;
    QLabel *m_empty;
    QString m_root;
    bool m_applyingStyle = false;
};
