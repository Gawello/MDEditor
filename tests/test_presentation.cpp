#include "TestHarness.h"
#include "app/EditorTab.h"
#include "app/MainWindow.h"
#include "app/PresentationWindow.h"
#include "editor/MarkdownEditor.h"

#include <QAction>
#include <QApplication>
#include <QFile>
#include <QKeyEvent>
#include <QPointer>
#include <QSettings>
#include <QTabWidget>
#include <QTemporaryDir>
#include <QTextBlock>
#include <QTextBrowser>
#include <QTextCursor>
#include <QTextDocument>

namespace {

void press(QWidget *widget, int key)
{
    QKeyEvent event(QEvent::KeyPress, key, Qt::NoModifier);
    QApplication::sendEvent(widget, &event);
}

QString shown(PresentationWindow *window)
{
    return window->view()->document()->toPlainText();
}

} // namespace

TEST_CASE(presentations_show_a_slide_at_a_time)
{
    QTemporaryDir dir;
    const QString path = dir.filePath(QStringLiteral("talk.md"));
    QFile file(path);
    CHECK(file.open(QIODevice::WriteOnly));
    file.write("---\ntags: [talk]\n---\n# Welcome\n\nHello\n\n---\n\n# Middle\n\n- a\n- b\n\n---\n\n# End\n\n```mermaid\npie\n\"x\": 1\n```\n");
    file.close();
    QSettings().remove(QStringLiteral("session"));
    QSettings().remove(QStringLiteral("window"));
    MainWindow window;
    window.resize(900, 600);
    window.show();
    CHECK(window.openFile(path));
    EditorTab *tab = nullptr;
    for (EditorTab *candidate : window.findChildren<EditorTab *>())
        tab = candidate->filePath() == QFileInfo(path).absoluteFilePath() ? candidate : tab;
    CHECK(tab != nullptr);
    if (!tab)
        return;
    // From the slide the cursor is in.
    tab->editor()->setTextCursor(QTextCursor(tab->editor()->document()->findBlockByNumber(10)));
    QPointer<PresentationWindow> presentation = window.startPresentation(tab);
    CHECK(presentation);
    if (!presentation)
        return;
    presentation->resize(800, 600);
    CHECK(presentation->slideCount() == 3);
    CHECK(presentation->currentSlide() == 1);
    CHECK(shown(presentation).contains(QStringLiteral("Middle")));
    CHECK(!shown(presentation).contains(QStringLiteral("Welcome")));
    CHECK(!shown(presentation).contains(QStringLiteral("tags"))); // no front matter

    press(presentation, Qt::Key_Right);
    CHECK(presentation->currentSlide() == 2);
    CHECK(shown(presentation).contains(QStringLiteral("End")));
    press(presentation, Qt::Key_Space); // the last slide stays
    CHECK(presentation->currentSlide() == 2);
    press(presentation, Qt::Key_Home);
    CHECK(presentation->currentSlide() == 0);
    CHECK(shown(presentation).contains(QStringLiteral("Hello")));
    press(presentation, Qt::Key_PageDown);
    press(presentation, Qt::Key_Left);
    CHECK(presentation->currentSlide() == 0);
    press(presentation, Qt::Key_End);
    CHECK(presentation->currentSlide() == 2);
    // The diagram on the last slide is drawn, not shown as code.
    CHECK(!shown(presentation).contains(QStringLiteral("pie")));

    // Esc ends it; the note's cursor goes to the slide shown last.
    press(presentation, Qt::Key_Escape);
    QApplication::processEvents();
    QApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
    CHECK(!presentation);
    CHECK(tab->editor()->textCursor().blockNumber() >= 15);
    CHECK(!tab->isModified());

    // Not for plain-text files.
    const QString code = dir.filePath(QStringLiteral("tool.py"));
    QFile py(code);
    CHECK(py.open(QIODevice::WriteOnly));
    py.write("a = 1\n---\nb = 2\n");
    py.close();
    CHECK(window.openFile(code));
    EditorTab *codeTab = nullptr;
    for (EditorTab *candidate : window.findChildren<EditorTab *>())
        codeTab = candidate->filePath() == QFileInfo(code).absoluteFilePath() ? candidate : codeTab;
    CHECK(codeTab && !window.startPresentation(codeTab));
}
