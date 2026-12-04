#pragma once

#include <QWidget>

class BookmarksPanel;
class FolderPanel;
class QLabel;
class QSplitter;
class QStackedWidget;
class SidebarSection;

// The left column, in one view, Windows-sidebar style: Favorites (bookmarks), the Vault (a fixed folder whose
// notes are indexed: links, backlinks, search, tags, graph) and Files (any folder being browsed). Sections fold to
// their headers; a folding section gives its space to the next open one below, so no header jumps.
class FileSidebar : public QWidget {
    Q_OBJECT

public:
    explicit FileSidebar(QWidget *parent = nullptr);

    BookmarksPanel *favorites() const { return m_favorites; }
    FolderPanel *vault() const { return m_vault; }
    FolderPanel *files() const { return m_files; }

    // An empty path: no vault, the section invites to open one.
    void setVaultRoot(const QString &path);
    QString vaultRoot() const;
    // Shows `path` in the Vault and in Files, where it's in their folders.
    void selectFile(const QString &path);

    enum class Section { Favorites, Vault, Files };
    bool isOpen(Section section) const;
    void setOpen(Section section, bool open);

    void restoreLayout();
    void saveLayout() const;

signals:
    void openVaultRequested();

protected:
    void changeEvent(QEvent *event) override;

private:
    SidebarSection *section(Section which) const;
    void toggle(SidebarSection *section);
    void applyStyle();

    BookmarksPanel *m_favorites;
    FolderPanel *m_vault;
    FolderPanel *m_files;
    QStackedWidget *m_vaultStack;
    QSplitter *m_splitter;
    QWidget *m_filler; // takes the free space when no open section is left to take it
    QLabel *m_vaultHint;
    SidebarSection *m_favoritesSection;
    SidebarSection *m_vaultSection;
    SidebarSection *m_filesSection;
};
