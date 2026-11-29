#include "TestHarness.h"
#include "editor/LivePreviewHighlighter.h"
#include "editor/MarkdownEditor.h"

#include <QTextBlock>
#include <QTextCursor>
#include <QTextLayout>

namespace {

// The point size of the character at `position` in `block` as laid out (collapsed markers are 0.1pt).
qreal sizeAt(const MarkdownEditor &editor, int block, int position)
{
    const QTextBlock b = editor.document()->findBlockByNumber(block);
    for (const QTextLayout::FormatRange &range : b.layout()->formats()) {
        if (position >= range.start && position < range.start + range.length && range.format.hasProperty(QTextFormat::FontPointSize))
            return range.format.fontPointSize();
    }
    return -1; // the default size
}

const BlockData *dataOf(const MarkdownEditor &editor, int block)
{
    return static_cast<const BlockData *>(editor.document()->findBlockByNumber(block).userData());
}

} // namespace

TEST_CASE(source_mode_shows_every_marker)
{
    MarkdownEditor editor;
    editor.resize(700, 500);
    editor.setMarkdown(QStringLiteral("# Title\n\nsome **bold** text\n\n$$\nx^2\n$$\n\n| a | b |\n|---|---|\n| 1 | 2 |\n\nend"));
    editor.setTextCursor(QTextCursor(editor.document()->lastBlock()));
    CHECK(sizeAt(editor, 0, 0) > 0 && sizeAt(editor, 0, 0) < 1); // "#" collapsed in live preview
    CHECK(sizeAt(editor, 2, 5) > 0 && sizeAt(editor, 2, 5) < 1); // "**" too
    CHECK(dataOf(editor, 4)->mathShown);

    editor.setSourceMode(true);
    CHECK(editor.sourceMode());
    CHECK(sizeAt(editor, 0, 0) < 0 || sizeAt(editor, 0, 0) >= 1);
    CHECK(sizeAt(editor, 2, 5) < 0 || sizeAt(editor, 2, 5) >= 1);
    CHECK(!dataOf(editor, 4)->mathShown);
    CHECK(dataOf(editor, 0)->info.type == md::BlockType::Heading); // still parsed: colors and fonts stay
    CHECK(!editor.document()->isModified());
    editor.grab(); // paints without tables, bullets or boxes

    editor.setSourceMode(false);
    CHECK(sizeAt(editor, 0, 0) > 0 && sizeAt(editor, 0, 0) < 1);
    CHECK(dataOf(editor, 4)->mathShown);
}

#include "app/EditorTab.h"
#include "app/MainWindow.h"

#include <QAction>
#include <QApplication>
#include <QMenu>
#include <QFile>
#include <QSettings>
#include <QTemporaryDir>

TEST_CASE(ctrl_e_switches_notes_to_source_mode)
{
    QTemporaryDir dir;
    const QString note = dir.filePath(QStringLiteral("a.md"));
    const QString code = dir.filePath(QStringLiteral("b.py"));
    for (const QString &path : {note, code}) {
        QFile file(path);
        CHECK(file.open(QIODevice::WriteOnly));
        file.write("# x\n");
    }
    QSettings().remove(QStringLiteral("session"));
    MainWindow window;
    window.show();
    QAction *live = nullptr;
    for (QAction *a : window.findChildren<QAction *>()) {
        if (a->text().remove(u'&') == QStringLiteral("Live Preview"))
            live = a;
    }
    CHECK(live != nullptr);
    if (!live)
        return;
    CHECK(window.openFile(note));
    EditorTab *tab = nullptr;
    for (EditorTab *t : window.findChildren<EditorTab *>())
        tab = t->filePath() == QFileInfo(note).absoluteFilePath() ? t : tab;
    CHECK(tab && tab->editor()->markdownMode() && !tab->editor()->sourceMode());
    live->trigger();
    CHECK(tab->editor()->markdownMode() && tab->editor()->sourceMode());
    live->trigger();
    CHECK(!tab->editor()->sourceMode());

    CHECK(window.openFile(code));
    EditorTab *codeTab = nullptr;
    for (EditorTab *t : window.findChildren<EditorTab *>())
        codeTab = t->filePath() == QFileInfo(code).absoluteFilePath() ? t : codeTab;
    CHECK(codeTab && !codeTab->editor()->markdownMode());
    live->trigger();
    CHECK(codeTab->editor()->markdownMode() && !codeTab->editor()->sourceMode());
    live->trigger();
    CHECK(!codeTab->editor()->markdownMode());
}

#include <QToolButton>

TEST_CASE(status_bar_shows_the_editing_mode)
{
    QTemporaryDir dir;
    const QString note = dir.filePath(QStringLiteral("m.md"));
    QFile file(note);
    CHECK(file.open(QIODevice::WriteOnly));
    file.write("# x\n");
    file.close();
    QSettings().remove(QStringLiteral("session"));
    MainWindow window;
    window.show();
    CHECK(window.openFile(note));
    auto *mode = window.findChild<QToolButton *>(QStringLiteral("editingMode"));
    CHECK(mode && mode->isVisible() && mode->text() == QStringLiteral("Live Preview"));
    QAction *live = nullptr, *reading = nullptr;
    for (QAction *a : window.findChildren<QAction *>()) {
        const QString text = QString(a->text()).remove(u'&');
        if (text == QStringLiteral("Live Preview") && a->shortcut() == QKeySequence(Qt::CTRL | Qt::Key_E))
            live = a;
        if (text == QStringLiteral("Reading Mode"))
            reading = a;
    }
    CHECK(live && reading);
    if (!mode || !live || !reading)
        return;
    live->trigger();
    CHECK(mode->text() == QStringLiteral("Source Mode"));
    live->trigger();
    reading->trigger();
    QApplication::processEvents();
    CHECK(mode->text() == QStringLiteral("Reading"));
    // Its menu switches modes too.
    emit mode->menu()->aboutToShow();
    mode->menu()->actions().at(1)->trigger(); // Source Mode
    CHECK(mode->text() == QStringLiteral("Source Mode"));
}

#include "app/AppSettings.h"

#include <QImage>
#include <QSettings>

TEST_CASE(indentation_guides_under_nested_items)
{
    MarkdownEditor editor;
    editor.resize(500, 300);
    editor.setMarkdown(QStringLiteral("- one\n    - two\n        - three\n\nend"));
    editor.setTextCursor(QTextCursor(editor.document()->lastBlock()));
    // A column left of "three" at the first item's marker: drawn on, or not.
    const auto column = [&](bool on) {
        AppSettings::instance().setValue(QLatin1String(AppSettings::indentGuidesKey), on);
        const QImage image = editor.viewport()->grab().toImage();
        const QTextBlock three = editor.document()->findBlockByNumber(2);
        const QRect line = editor.cursorRect(QTextCursor(three));
        QTextCursor marker(editor.document()->findBlockByNumber(0));
        const int x = editor.cursorRect(marker).left();
        int painted = 0;
        for (int dx = -2; dx <= 12; ++dx) {
            const QColor c = image.pixelColor(x + dx, line.center().y());
            painted += c != image.pixelColor(image.width() - 2, line.center().y());
        }
        return painted;
    };
    CHECK(column(true) > column(false));
    QSettings().remove(QLatin1String(AppSettings::indentGuidesKey));
}
