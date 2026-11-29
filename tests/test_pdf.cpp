#include "TestHarness.h"
#include "app/EditorTab.h"
#include "app/MainWindow.h"
#include "editor/LivePreviewHighlighter.h"
#include "editor/MarkdownEditor.h"
#include "pdf/PdfPages.h"
#include "pdf/PdfViewer.h"

#include <QAction>
#include <QApplication>
#include <QClipboard>
#include <QElapsedTimer>
#include <QFile>
#include <QPainter>
#include <QPdfWriter>
#include <QSettings>
#include <QTabWidget>
#include <QTemporaryDir>
#include <QTextBlock>
#include <QTextCursor>
#include <QThread>

namespace {

// A PDF with a line of text on each page.
void writePdf(const QString &path, const QStringList &pages)
{
    QPdfWriter writer(path);
    writer.setResolution(72);
    QPainter painter(&writer);
    QFont font(QStringLiteral("DejaVu Sans"));
    font.setPointSize(24);
    painter.setFont(font);
    for (qsizetype i = 0; i < pages.size(); ++i) {
        if (i > 0)
            writer.newPage();
        painter.drawText(QPointF(72, 120), pages[i]);
    }
}

QByteArray readBytes(const QString &path)
{
    QFile file(path);
    return file.open(QIODevice::ReadOnly) ? file.readAll() : QByteArray();
}

QAction *action(MainWindow &window, const QString &text)
{
    for (QAction *candidate : window.findChildren<QAction *>()) {
        if (QString(candidate->text()).remove(u'&') == text)
            return candidate;
    }
    return nullptr;
}

EditorTab *currentTab(MainWindow &window)
{
    for (QTabWidget *pane : window.findChildren<QTabWidget *>()) {
        if (auto *tab = qobject_cast<EditorTab *>(pane->currentWidget()); tab && tab->isVisible())
            return tab;
    }
    return nullptr;
}

// Waits for something that happens over a few event loop turns (search results arrive a page at a time).
bool waitFor(const std::function<bool()> &done, int milliseconds = 3000)
{
    QElapsedTimer timer;
    timer.start();
    while (!done() && timer.elapsed() < milliseconds) {
        QApplication::processEvents();
        QThread::msleep(5);
    }
    return done();
}

} // namespace

TEST_CASE(pdf_page_anchors)
{
    CHECK(PdfPages::pageFromAnchor(QStringLiteral("page=3")) == 2);
    CHECK(PdfPages::pageFromAnchor(QStringLiteral("page=1&zoom=50")) == 0);
    CHECK(PdfPages::pageFromAnchor(QStringLiteral("Page=2")) == 1);
    CHECK(PdfPages::pageFromAnchor(QStringLiteral("page=0")) == -1);
    CHECK(PdfPages::pageFromAnchor(QStringLiteral("Heading")) == -1);
    int page = -1;
    CHECK(PdfPages::splitTarget(QStringLiteral("docs/a.pdf#page=4"), &page) == QStringLiteral("docs/a.pdf"));
    CHECK(page == 3);
    CHECK(PdfPages::splitTarget(QStringLiteral("a.pdf"), &page) == QStringLiteral("a.pdf"));
    CHECK(page == 0);
    CHECK(PdfPages::isPdf(QStringLiteral("x/Report.PDF")));
    CHECK(!PdfPages::isPdf(QStringLiteral("x/report.md")));
}

TEST_CASE(pdf_files_open_in_a_viewer_tab)
{
    if (!PdfPages::isAvailable())
        return; // built without Qt Pdf: PDFs go to the system's viewer
    QTemporaryDir dir;
    const QString path = dir.filePath(QStringLiteral("doc.pdf"));
    writePdf(path, {QStringLiteral("Alpha page"), QStringLiteral("Beta page"), QStringLiteral("Gamma and Beta")});
    const QByteArray original = readBytes(path);
    CHECK(!original.isEmpty());
    QSettings().remove(QStringLiteral("session"));
    QSettings().remove(QStringLiteral("window"));
    {
        MainWindow window;
        window.resize(1000, 700);
        window.show();
        CHECK(window.openFile(path));
        EditorTab *tab = currentTab(window);
        CHECK(tab && tab->pdfViewer());
        if (!tab || !tab->pdfViewer())
            return;
        PdfViewer *pdf = tab->pdfViewer();
        CHECK(pdf->pageCount() == 3);
        CHECK(pdf->currentPage() == 0);
        CHECK(!tab->editor()->isVisible());
        CHECK(tab->editor()->isReadOnly());
        CHECK(!tab->isModified());
        CHECK(pdf->pageText(0).contains(QStringLiteral("Alpha")));
        CHECK(pdf->pageText(2).contains(QStringLiteral("Gamma")));

        // Pages and zoom.
        pdf->goToPage(2);
        CHECK(pdf->currentPage() == 2);
        pdf->goToPage(99);
        CHECK(pdf->currentPage() == 2);
        const qreal before = pdf->zoomFactor();
        action(window, QStringLiteral("Zoom In"))->trigger();
        CHECK(pdf->zoomFactor() > before);
        pdf->zoomOut();
        pdf->zoomOut();
        CHECK(pdf->zoomFactor() < before + 0.001);
        pdf->fitWidth();

        // Search: Ctrl+F goes to the PDF's search field; matches on two pages.
        action(window, QStringLiteral("Find…"))->trigger();
        pdf->find(QStringLiteral("Beta"));
        CHECK(waitFor([&] { return pdf->matchCount() == 2; }));
        CHECK(waitFor([&] { return pdf->currentMatch() == 0; }));
        CHECK(pdf->currentPage() == 1);
        action(window, QStringLiteral("Find Next"))->trigger();
        CHECK(pdf->currentMatch() == 1);
        CHECK(pdf->currentPage() == 2);
        pdf->findNext(); // wraps around
        CHECK(pdf->currentMatch() == 0);
        pdf->find(QString());

        // Saving never writes text over the PDF.
        action(window, QStringLiteral("Save"))->trigger();
        CHECK(readBytes(path) == original);

        // [[doc.pdf#page=2]] opens the page.
        QFile note(dir.filePath(QStringLiteral("note.md")));
        CHECK(note.open(QIODevice::WriteOnly));
        note.write("See [[doc.pdf#page=2]]\n");
        note.close();
        CHECK(window.openFile(note.fileName()));
        EditorTab *noteTab = currentTab(window);
        CHECK(noteTab && !noteTab->pdfViewer());
        noteTab->editor()->openLink(QStringLiteral("doc.pdf#page=2")); // Ctrl+click: in its tab, not the system's viewer
        CHECK(currentTab(window) && currentTab(window)->pdfViewer() == pdf);
        CHECK(pdf->currentPage() == 1);
        pdf->goToPage(0);
        window.findChild<QTabWidget *>()->setCurrentWidget(noteTab);
        emit noteTab->editor()->linkRequested(path, QStringLiteral("page=3"), false);
        CHECK(currentTab(window) && currentTab(window)->pdfViewer() == pdf);
        CHECK(pdf->currentPage() == 2);
        pdf->goToPage(1);

        // Changed on disk: shown again, at the same page.
        writePdf(path, {QStringLiteral("One"), QStringLiteral("Two"), QStringLiteral("Three"), QStringLiteral("Four")});
        tab->checkDisk();
        CHECK(waitFor([&] { return pdf->pageCount() == 4; }));
        CHECK(pdf->currentPage() == 1);
        CHECK(!tab->isModified());

        // Split: another view of the same PDF.
        action(window, QStringLiteral("Split Right"))->trigger();
        QList<EditorTab *> views;
        for (EditorTab *view : window.findChildren<EditorTab *>()) {
            if (view->filePath() == tab->filePath())
                views << view;
        }
        CHECK(views.size() == 2);
        for (EditorTab *view : views)
            CHECK(view->pdfViewer() && view->pdfViewer()->pageCount() == 4);

        // Save As makes a copy (and the tab shows the copy from then on, as for text).
        const QByteArray current = readBytes(path);
        QString error;
        const QString copy = dir.filePath(QStringLiteral("copy.pdf"));
        CHECK(views[0]->save(copy, error) == EditorTab::SaveResult::Saved);
        CHECK(readBytes(copy) == current);
        CHECK(readBytes(path) == current);
        CHECK(views[0]->filePath() == QFileInfo(copy).absoluteFilePath());
        window.close(); // writes the session
    }
    // The session brings the PDF back.
    {
        MainWindow window;
        window.restoreSession({});
        bool found = false;
        for (EditorTab *view : window.findChildren<EditorTab *>())
            found = found || (view->filePath() == QFileInfo(path).absoluteFilePath() && view->pdfViewer());
        CHECK(found);
    }
    QSettings().remove(QStringLiteral("session"));
}

TEST_CASE(pdf_pages_are_embedded_in_notes)
{
    if (!PdfPages::isAvailable())
        return;
    QTemporaryDir dir;
    writePdf(dir.filePath(QStringLiteral("doc.pdf")), {QStringLiteral("First"), QStringLiteral("Second")});
    const QImage page = PdfPages::render(dir.filePath(QStringLiteral("doc.pdf")), 1, 300);
    CHECK(!page.isNull());
    CHECK(page.width() == 300 && page.height() > 300); // portrait
    CHECK(PdfPages::render(dir.filePath(QStringLiteral("doc.pdf")), 5, 300).isNull());
    CHECK(PdfPages::render(dir.filePath(QStringLiteral("missing.pdf")), 0, 300).isNull());

    MarkdownEditor editor;
    editor.resize(600, 400);
    editor.setDocumentPath(dir.filePath(QStringLiteral("note.md")));
    editor.setMarkdown(QStringLiteral("![[doc.pdf#page=2]]\n\n![[doc.pdf]]\n\n![[missing.pdf]]\n\nend"));
    editor.setTextCursor(QTextCursor(editor.document()->lastBlock()));
    const auto data = [&](int block) {
        return static_cast<const BlockData *>(editor.document()->findBlockByNumber(block).userData());
    };
    CHECK(data(0)->imageShown);
    CHECK(data(2)->imageShown);
    CHECK(!data(4)->imageShown); // stays a link
}
