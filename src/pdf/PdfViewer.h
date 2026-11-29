#pragma once

#include <QByteArray>
#include <QWidget>

#include <memory>

// Obsidian's PDF view: pages one under another, a toolbar for the page, zoom (fit width, fit page, steps),
// the document's outline, search with the matches highlighted, and Copy Page Text. Password-protected files
// ask for the password in place. Only built with Qt Pdf (PdfPages::isAvailable()); without it the widget
// says so.
class PdfViewer : public QWidget {
    Q_OBJECT

public:
    explicit PdfViewer(QWidget *parent = nullptr);
    ~PdfViewer() override;

    // Shows the file's bytes (read off the GUI thread by the caller). Showing the same file again (a reload)
    // keeps the page. False if they aren't a PDF; a locked one opens, asking for its password.
    bool open(const QByteArray &data, QString &error);
    const QByteArray &data() const;
    bool isLocked() const; // waiting for a password

    int pageCount() const;
    int currentPage() const; // from 0
    void goToPage(int page);

    void zoomIn();
    void zoomOut();
    void resetZoom(); // fit the width, as when opened
    void fitWidth();
    void fitPage();
    qreal zoomFactor() const;

    void openFind(); // focuses the search field
    void findNext();
    void findPrevious();
    void find(const QString &text);
    int matchCount() const;
    int currentMatch() const; // from 0, -1 if none

    QString pageText(int page) const;
    void setOutlineVisible(bool visible);
    bool isOutlineVisible() const;
    bool hasOutline() const;

    // Used by the tests: the password field's answer.
    void unlock(const QString &password);

signals:
    void statusMessage(const QString &message);
    void currentPageChanged(int page);

protected:
    bool eventFilter(QObject *watched, QEvent *event) override;

private:
    struct Private;
    std::unique_ptr<Private> d;
};
