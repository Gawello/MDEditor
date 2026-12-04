#include "panels/FileSidebar.h"

#include "app/FileActions.h"
#include "editor/EditorTheme.h"
#include "panels/BookmarksPanel.h"
#include "panels/FolderPanel.h"

#include <QDir>
#include <QEvent>
#include <QLabel>
#include <QPushButton>
#include <QSettings>
#include <QSplitter>
#include <QSplitterHandle>
#include <QStackedWidget>
#include <QToolButton>
#include <QVBoxLayout>

#include <algorithm>
#include <functional>

namespace {

constexpr int minimumOpenHeight = 70;

// The grip above the filler would be a handle on nothing. Hiding it doesn't last: the splitter shows it again
// whenever it recalculates.
class BlankHandle : public QSplitterHandle {
public:
    using QSplitterHandle::QSplitterHandle;

protected:
    void paintEvent(QPaintEvent *) override {}
};

class SidebarSplitter : public QSplitter {
public:
    using QSplitter::QSplitter;

protected:
    QSplitterHandle *createHandle() override
    {
        // One per widget, in order, and the filler is the fourth.
        if (++m_handles < 4)
            return QSplitter::createHandle();
        auto *handle = new BlankHandle(orientation(), this);
        handle->setEnabled(false);
        return handle;
    }

private:
    int m_handles = 0;
};

} // namespace

// A titled part of the sidebar that folds to its header.
class SidebarSection : public QWidget {
public:
    SidebarSection(const QString &title, const QString &name, QWidget *content, QWidget *parent)
        : QWidget(parent)
        , m_header(new QToolButton(this))
        , m_content(content)
    {
        setObjectName(name);
        m_header->setObjectName(name + QStringLiteral("Header"));
        m_header->setText(title);
        m_header->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
        m_header->setAutoRaise(true);
        m_header->setArrowType(Qt::DownArrow);
        m_header->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
        m_header->setFocusPolicy(Qt::NoFocus);
        QFont font = m_header->font();
        font.setBold(true);
        m_header->setFont(font);
        auto *layout = new QVBoxLayout(this);
        layout->setContentsMargins(0, 0, 0, 0);
        layout->setSpacing(0);
        layout->addWidget(m_header);
        layout->addWidget(content, 1);
        connect(m_header, &QToolButton::clicked, this, [this] {
            if (onHeaderClicked)
                onHeaderClicked();
        });
    }

    bool isOpen() const { return m_open; }
    int headerHeight() const { return m_header->sizeHint().height(); }
    QToolButton *header() const { return m_header; }

    std::function<void()> onHeaderClicked;
    int openHeight = 0; // to return to when reopened

    void setOpen(bool open)
    {
        m_open = open;
        m_header->setArrowType(open ? Qt::DownArrow : Qt::RightArrow);
        m_content->setVisible(open);
        // Folded, the splitter must not give it more than the header.
        setMaximumHeight(open ? QWIDGETSIZE_MAX : m_header->sizeHint().height());
    }

private:
    QToolButton *m_header;
    QWidget *m_content;
    bool m_open = true;
};

FileSidebar::FileSidebar(QWidget *parent)
    : QWidget(parent)
    , m_favorites(new BookmarksPanel(this))
    , m_vault(new FolderPanel(this))
    , m_files(new FolderPanel(this))
    , m_vaultStack(new QStackedWidget(this))
    , m_splitter(new SidebarSplitter(Qt::Vertical, this))
    , m_filler(new QWidget(this))
{
    m_vault->setObjectName(QStringLiteral("vaultPanel"));
    m_files->setObjectName(QStringLiteral("filesPanel"));
    auto *invitation = new QWidget(m_vaultStack);
    m_vaultHint = new QLabel(tr("A vault is a folder of linked notes: links, backlinks, search, tags and the graph work "
                                "on it, whatever folder Files shows. Without one they follow the folder in Files."),
                             invitation);
    m_vaultHint->setWordWrap(true);
    auto *openVault = new QPushButton(tr("Open Vault…"), invitation);
    openVault->setObjectName(QStringLiteral("openVault"));
    connect(openVault, &QPushButton::clicked, this, &FileSidebar::openVaultRequested);
    auto *invitationLayout = new QVBoxLayout(invitation);
    invitationLayout->setContentsMargins(12, 6, 12, 6);
    invitationLayout->addWidget(m_vaultHint);
    invitationLayout->addWidget(openVault, 0, Qt::AlignLeft);
    invitationLayout->addStretch();
    m_vaultStack->addWidget(invitation);
    m_vaultStack->addWidget(m_vault);

    m_favoritesSection = new SidebarSection(tr("Favorites"), QStringLiteral("favoritesSection"), m_favorites, m_splitter);
    m_vaultSection = new SidebarSection(tr("Vault"), QStringLiteral("vaultSection"), m_vaultStack, m_splitter);
    m_filesSection = new SidebarSection(tr("Files"), QStringLiteral("filesSection"), m_files, m_splitter);
    m_splitter->addWidget(m_favoritesSection);
    m_splitter->addWidget(m_vaultSection);
    m_splitter->addWidget(m_filesSection);
    m_splitter->addWidget(m_filler);
    m_splitter->setChildrenCollapsible(false);
    m_splitter->setStretchFactor(0, 0);
    m_splitter->setStretchFactor(1, 1);
    m_splitter->setStretchFactor(2, 1);
    m_splitter->setStretchFactor(3, 1);
    m_splitter->setSizes({120, 220, 300, 0});
    m_filler->hide();
    for (SidebarSection *s : {m_favoritesSection, m_vaultSection, m_filesSection})
        s->onHeaderClicked = [this, s] { toggle(s); };

    auto *layout = new QVBoxLayout(this);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->addWidget(m_splitter);
    applyStyle();

    // A favorite folder opens in Files (unfolding it).
    connect(m_favorites, &BookmarksPanel::folderActivated, this, [this] {
        if (!m_filesSection->isOpen())
            toggle(m_filesSection);
    });
    connect(m_vault, &FolderPanel::openFolderRequested, this, &FileSidebar::openVaultRequested);
}

SidebarSection *FileSidebar::section(Section which) const
{
    switch (which) {
    case Section::Favorites:
        return m_favoritesSection;
    case Section::Vault:
        return m_vaultSection;
    case Section::Files:
        break;
    }
    return m_filesSection;
}

bool FileSidebar::isOpen(Section which) const
{
    return section(which)->isOpen();
}

void FileSidebar::setOpen(Section which, bool open)
{
    if (section(which)->isOpen() != open)
        toggle(section(which));
}

// Sizes are set explicitly, because left to itself the splitter hands freed space to the sections above and
// pushes a folded header to the bottom of the window. A folding section gives its space to the next open one
// below, or to the filler, so nothing above it moves.
void FileSidebar::toggle(SidebarSection *section)
{
    const QList<SidebarSection *> sections{m_favoritesSection, m_vaultSection, m_filesSection};
    const int index = int(sections.indexOf(section));
    const int fillerIndex = int(sections.size());
    QList<int> sizes = m_splitter->sizes();
    const int headerHeight = section->headerHeight();
    // The filler's size here includes its handle. Left out, the splitter would make up the difference by moving
    // every section a little.
    const int handle = m_splitter->handleWidth();
    if (!m_filler->isHidden())
        sizes[fillerIndex] += handle;

    if (section->isOpen()) {
        section->openHeight = sizes[index];
        section->setOpen(false);
        int taker = fillerIndex;
        for (int i = index + 1; i < sections.size(); ++i) {
            if (sections[i]->isOpen()) {
                taker = i;
                break;
            }
        }
        sizes[taker] += sizes[index] - headerHeight;
        sizes[index] = headerHeight;
    } else {
        section->setOpen(true);
        const int wanted = std::max(section->openHeight, minimumOpenHeight);
        int needed = wanted - sizes[index];
        sizes[index] = wanted;
        // From the filler first, then from the open sections, the nearest below first.
        QList<int> givers{fillerIndex};
        for (int i = index + 1; i < sections.size(); ++i)
            givers << i;
        for (int i = index - 1; i >= 0; --i)
            givers << i;
        for (const int giver : givers) {
            if (giver != fillerIndex && !sections[giver]->isOpen())
                continue;
            const int floor = giver == fillerIndex ? 0 : minimumOpenHeight;
            const int taken = std::clamp(sizes[giver] - floor, 0, needed);
            sizes[giver] -= taken;
            needed -= taken;
        }
        sizes[index] -= needed; // what nobody could give
    }

    const bool fillerShown = sizes[fillerIndex] > handle;
    sizes[fillerIndex] = fillerShown ? sizes[fillerIndex] - handle : 0;
    m_filler->setVisible(fillerShown);
    m_splitter->setSizes(sizes);
}

void FileSidebar::setVaultRoot(const QString &path)
{
    if (path.isEmpty()) {
        m_vaultStack->setCurrentIndex(0);
        return;
    }
    if (m_vault->rootPath() != QDir(path).absolutePath())
        m_vault->setRootPath(path);
    m_vaultStack->setCurrentWidget(m_vault);
}

QString FileSidebar::vaultRoot() const
{
    return m_vaultStack->currentWidget() == m_vault ? m_vault->rootPath() : QString();
}

void FileSidebar::selectFile(const QString &path)
{
    const QString vault = vaultRoot();
    if (!vault.isEmpty() && FileActions::isSameOrInside(path, vault))
        m_vault->selectFile(path);
    if (FileActions::isSameOrInside(path, m_files->rootPath()))
        m_files->selectFile(path);
}

void FileSidebar::restoreLayout()
{
    const QSettings settings;
    m_splitter->restoreState(settings.value(QStringLiteral("window/fileSidebar")).toByteArray());
    m_favoritesSection->setOpen(settings.value(QStringLiteral("window/favoritesOpen"), true).toBool());
    m_vaultSection->setOpen(settings.value(QStringLiteral("window/vaultOpen"), true).toBool());
    m_filesSection->setOpen(settings.value(QStringLiteral("window/filesOpen"), true).toBool());
    m_filler->setVisible(!m_filesSection->isOpen());
}

void FileSidebar::saveLayout() const
{
    QSettings settings;
    settings.setValue(QStringLiteral("window/fileSidebar"), m_splitter->saveState());
    settings.setValue(QStringLiteral("window/favoritesOpen"), m_favoritesSection->isOpen());
    settings.setValue(QStringLiteral("window/vaultOpen"), m_vaultSection->isOpen());
    settings.setValue(QStringLiteral("window/filesOpen"), m_filesSection->isOpen());
}

void FileSidebar::changeEvent(QEvent *event)
{
    QWidget::changeEvent(event);
    if (event->type() == QEvent::PaletteChange)
        applyStyle();
}

void FileSidebar::applyStyle()
{
    const QPalette colors = palette();
    const QString style = QStringLiteral("color: %1;").arg(
        EditorTheme::mix(colors.color(QPalette::Window), colors.color(QPalette::WindowText), 0.6).name());
    if (m_vaultHint->styleSheet() != style) // setting it sends another PaletteChange
        m_vaultHint->setStyleSheet(style);
}
