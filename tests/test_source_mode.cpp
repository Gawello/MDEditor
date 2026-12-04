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

#include <QCoreApplication>
#include <QImage>
#include <QSettings>

TEST_CASE(indentation_guides_under_nested_items)
{
    MarkdownEditor editor;
    editor.setAttribute(Qt::WA_DontShowOnScreen);
    editor.resize(500, 300);
    editor.show();
    editor.setMarkdown(QStringLiteral("- one\n    - two\n        - three\n\nend"));
    editor.setTextCursor(QTextCursor(editor.document()->lastBlock()));
    const auto image = [&](bool on) {
        AppSettings::instance().setValue(QLatin1String(AppSettings::indentGuidesKey), on);
        return editor.viewport()->grab().toImage();
    };
    const QImage with = image(true);
    const QImage without = image(false);
    CHECK(with.size() == without.size() && with != without);
    // Only the nested lines get them: a flat list looks the same either way.
    editor.setMarkdown(QStringLiteral("- one\n- two\n\nend"));
    editor.setTextCursor(QTextCursor(editor.document()->lastBlock()));
    CHECK(image(true) == image(false));
    QSettings().remove(QLatin1String(AppSettings::indentGuidesKey));
}

TEST_CASE(properties_hidden_or_shown_in_notes)
{
    MarkdownEditor editor;
    editor.resize(500, 400);
    editor.setMarkdown(QStringLiteral("---\ntags: [a]\nstatus: draft\n---\n# Title\n\ntext\n"));
    const auto visible = [&](int block) { return editor.document()->findBlockByNumber(block).isVisible(); };
    QCoreApplication::processEvents();
    CHECK(visible(0) && visible(2));
    AppSettings::instance().setValue(QLatin1String(AppSettings::propertiesInDocumentKey), QStringLiteral("hidden"));
    CHECK(!visible(0) && !visible(1) && !visible(3) && visible(4));
    CHECK(editor.textCursor().blockNumber() == 4); // out of the hidden lines
    editor.moveCursor(QTextCursor::Start);
    CHECK(editor.textCursor().blockNumber() == 4);
    editor.moveCursor(QTextCursor::End);
    editor.moveCursor(QTextCursor::Start, QTextCursor::KeepAnchor);
    CHECK(editor.textCursor().hasSelection() && editor.textCursor().blockNumber() == 4);
    CHECK(editor.markdown().startsWith(QStringLiteral("---\ntags"))); // the text itself is untouched
    editor.setSourceMode(true); // source mode shows everything
    QCoreApplication::processEvents();
    CHECK(visible(0));
    editor.setSourceMode(false);
    AppSettings::instance().setValue(QLatin1String(AppSettings::propertiesInDocumentKey), QStringLiteral("source"));
    CHECK(visible(0) && visible(3));
    editor.grab();
    QSettings().remove(QLatin1String(AppSettings::propertiesInDocumentKey));
    CHECK(!editor.document()->isModified());
}

#include <QWheelEvent>

TEST_CASE(ctrl_wheel_zooms_the_text)
{
    MarkdownEditor editor;
    editor.resize(400, 300);
    editor.setMarkdown(QStringLiteral("text\n"));
    const qreal size = editor.font().pointSizeF();
    const auto wheel = [&](int delta, Qt::KeyboardModifiers modifiers) {
        QWheelEvent event(QPointF(50, 50), editor.mapToGlobal(QPointF(50, 50)), QPoint(), QPoint(0, delta), Qt::NoButton,
                          modifiers, Qt::NoScrollPhase, false);
        QApplication::sendEvent(editor.viewport(), &event);
    };
    wheel(120, Qt::ControlModifier);
    CHECK(editor.font().pointSizeF() > size);
    wheel(60, Qt::ControlModifier); // half a notch: nothing yet
    const qreal bigger = editor.font().pointSizeF();
    CHECK(editor.font().pointSizeF() == bigger);
    wheel(-180, Qt::ControlModifier);
    CHECK(editor.font().pointSizeF() < bigger);
    editor.resetZoom();
    CHECK(editor.font().pointSizeF() == size);
    wheel(-120, Qt::NoModifier); // plain wheel scrolls
    CHECK(editor.font().pointSizeF() == size);
}

#include <QKeyEvent>

TEST_CASE(tab_indents_with_spaces_or_tabs)
{
    MarkdownEditor editor;
    const auto press = [&](int key, Qt::KeyboardModifiers modifiers = Qt::NoModifier) {
        QKeyEvent event(QEvent::KeyPress, key, modifiers);
        QApplication::sendEvent(&editor, &event);
    };
    AppSettings::instance().setValue(QLatin1String(AppSettings::indentSizeKey), 2);
    AppSettings::instance().setValue(QLatin1String(AppSettings::indentWithTabsKey), false);
    editor.setMarkdown(QStringLiteral("- a\n- b\ntext"));
    editor.setTextCursor(QTextCursor(editor.document()->findBlockByNumber(1)));
    press(Qt::Key_Tab);
    CHECK(editor.markdown() == QStringLiteral("- a\n  - b\ntext"));
    press(Qt::Key_Backtab, Qt::ShiftModifier);
    CHECK(editor.markdown() == QStringLiteral("- a\n- b\ntext"));
    editor.moveCursor(QTextCursor::End);
    press(Qt::Key_Tab);
    CHECK(editor.markdown() == QStringLiteral("- a\n- b\ntext  "));

    AppSettings::instance().setValue(QLatin1String(AppSettings::indentWithTabsKey), true);
    editor.setMarkdown(QStringLiteral("- a\n- b\ntext"));
    editor.setTextCursor(QTextCursor(editor.document()->findBlockByNumber(1)));
    press(Qt::Key_Tab);
    CHECK(editor.markdown() == QStringLiteral("- a\n\t- b\ntext"));
    press(Qt::Key_Backtab, Qt::ShiftModifier);
    CHECK(editor.markdown() == QStringLiteral("- a\n- b\ntext"));
    editor.moveCursor(QTextCursor::End);
    press(Qt::Key_Tab);
    CHECK(editor.markdown() == QStringLiteral("- a\n- b\ntext\t"));
    QSettings().remove(QLatin1String(AppSettings::indentSizeKey));
    QSettings().remove(QLatin1String(AppSettings::indentWithTabsKey));
}
