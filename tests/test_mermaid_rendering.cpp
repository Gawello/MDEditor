#include "TestHarness.h"
#include "app/Export.h"
#include "editor/EditorTheme.h"
#include "editor/LivePreviewHighlighter.h"
#include "editor/MarkdownEditor.h"
#include "editor/MermaidRenderer.h"

#include <QAbstractTextDocumentLayout>
#include <QApplication>
#include <QFile>
#include <QTemporaryDir>
#include <QTextBlock>
#include <QTextCursor>
#include <QTextDocument>
#include <QTextFragment>
#include <QTextImageFormat>

#include <memory>

namespace {

const BlockData *dataOf(const MarkdownEditor &editor, int block)
{
    return static_cast<const BlockData *>(editor.document()->findBlockByNumber(block).userData());
}

void cursorTo(MarkdownEditor &editor, int block)
{
    editor.setTextCursor(QTextCursor(editor.document()->findBlockByNumber(block)));
}

qreal heightOf(const MarkdownEditor &editor, int block)
{
    return editor.document()->documentLayout()->blockBoundingRect(editor.document()->findBlockByNumber(block)).height();
}

const QString flowchart = QStringLiteral("graph TD\nA[Start] --> B{Choice}\nB -->|yes| C[Done]\nB -->|no| A");

MermaidRenderer::Style testStyle()
{
    EditorTheme theme;
    theme.text = Qt::black;
    theme.accent = QColor(0x70, 0x52, 0xd8);
    return MermaidRenderer::styleFor(theme, QFont(), Qt::white);
}

} // namespace

TEST_CASE(mermaid_renderer_draws_supported_diagrams)
{
    const MermaidRenderer::Style style = testStyle();
    for (const QString &source :
         {flowchart, QStringLiteral("sequenceDiagram\nA->>B: hi\nB-->>A: back"), QStringLiteral("pie\n\"a\": 2\n\"b\": 1"),
          QStringLiteral("stateDiagram-v2\n[*] --> A\nA --> [*]"), QStringLiteral("classDiagram\nA <|-- B\nA : +x"),
          QStringLiteral("gantt\nsection S\nTask :a1, 2024-01-01, 3d\nNext :after a1, 2d"),
          QStringLiteral("erDiagram\nA ||--o{ B : has"), QStringLiteral("mindmap\n  root\n    child"),
          QStringLiteral("timeline\n  2020 : one : two"), QStringLiteral("journey\ntitle A\nsection S\n  task: 5: Me"),
          QStringLiteral("quadrantChart\nx-axis Low --> High\nA: [0.2, 0.8]"),
          QStringLiteral("xychart-beta\nx-axis [a, b]\nbar [1, 2]\nline [2, 1]"),
          QStringLiteral("gitGraph\ncommit\nbranch dev\ncommit\ncheckout main\nmerge dev"),
          QStringLiteral("sankey-beta\na,b,2\nb,c,1\nb,d,1")}) {
        CHECK(MermaidRenderer::canDraw(source));
        const QImage image = MermaidRenderer::image(source, style);
        CHECK(!image.isNull());
        CHECK(image.width() > 20 && image.height() > 20);
    }
    CHECK(!MermaidRenderer::canDraw(QStringLiteral("block-beta\na b")));
    CHECK(!MermaidRenderer::canDraw(QStringLiteral("graph TD")));
    CHECK(MermaidRenderer::image(QStringLiteral("not a diagram"), style).isNull());

    // Fitted into the space it's given, never enlarged; cached.
    const QPixmap &narrow = MermaidRenderer::instance().render(flowchart, style, QSizeF(60, 5000), 1);
    CHECK(!narrow.isNull());
    CHECK(narrow.deviceIndependentSize().width() <= 60.5);
    const QPixmap &low = MermaidRenderer::instance().render(flowchart, style, QSizeF(5000, 50), 1);
    CHECK(low.deviceIndependentSize().height() <= 50.5);
    const QPixmap &wide = MermaidRenderer::instance().render(flowchart, style, QSizeF(5000, 5000), 1);
    CHECK(wide.deviceIndependentSize().width() > 60.5);
    CHECK(wide.deviceIndependentSize().width() < 5000);
    CHECK(&MermaidRenderer::instance().render(flowchart, style, QSizeF(5000, 5000), 1) == &wide);
}

TEST_CASE(mermaid_fences_are_drawn_outside_the_cursor)
{
    MarkdownEditor editor;
    editor.resize(700, 500);
    editor.setMarkdown(QStringLiteral("Intro\n\n```mermaid\n") + flowchart + QStringLiteral("\n```\n\nend"));
    // Blocks: 0 Intro, 1 blank, 2 fence, 3-6 diagram, 7 closing fence, 8 blank, 9 end.
    cursorTo(editor, 9);
    CHECK(dataOf(editor, 2)->diagramShown);
    CHECK(dataOf(editor, 2)->diagram == flowchart);
    for (int i = 3; i <= 7; ++i) {
        CHECK(dataOf(editor, i)->inDiagram);
        CHECK(heightOf(editor, i) < 0.5 * heightOf(editor, 0));
    }
    CHECK(heightOf(editor, 2) > 4 * heightOf(editor, 0)); // as tall as the drawing
    CHECK(editor.markdown().contains(QStringLiteral("B -->|yes| C[Done]"))); // the text never changes

    // The cursor anywhere in the fence shows all of its source.
    cursorTo(editor, 5);
    CHECK(!dataOf(editor, 2)->diagramShown);
    for (int i = 3; i <= 7; ++i)
        CHECK(!dataOf(editor, i)->inDiagram);
    cursorTo(editor, 2);
    CHECK(!dataOf(editor, 2)->diagramShown);
    cursorTo(editor, 0);
    CHECK(dataOf(editor, 2)->diagramShown);
    CHECK(dataOf(editor, 5)->inDiagram);

    // An edit made elsewhere (another view of the note, undo) while the cursor is outside: drawn anew.
    QTextCursor edit(editor.document()->findBlockByNumber(4));
    edit.movePosition(QTextCursor::EndOfBlock);
    edit.insertText(QStringLiteral(" --> D[New]"));
    QApplication::processEvents();
    CHECK(dataOf(editor, 2)->diagram.contains(QStringLiteral("D[New]")));

    // Typing a new fence: code while the cursor is in it, a drawing once it leaves.
    editor.setMarkdown(QStringLiteral("x\n"));
    QTextCursor typing(editor.document());
    typing.movePosition(QTextCursor::End);
    editor.setTextCursor(typing);
    editor.insertPlainText(QStringLiteral("```mermaid\npie\n\"a\": 1\n```"));
    CHECK(!dataOf(editor, 1)->diagramShown);
    cursorTo(editor, 0);
    CHECK(dataOf(editor, 1)->diagramShown);
}

TEST_CASE(mermaid_fences_that_cant_be_drawn_stay_code)
{
    MarkdownEditor editor;
    editor.resize(700, 500);
    // Unsupported type, nothing to draw, an ordinary code fence, and an unclosed fence at the end.
    editor.setMarkdown(QStringLiteral("```mermaid\njourney\ntitle X\n```\n\n```mermaid\ngraph TD\n```\n\n```js\nlet a\n```\n\n"
                                      "```mermaid\ngraph TD\nA-->B\n\nend"));
    cursorTo(editor, 0);
    editor.setTextCursor(QTextCursor(editor.document()->findBlockByNumber(9)));
    CHECK(!dataOf(editor, 0)->diagramShown);
    CHECK(!dataOf(editor, 1)->inDiagram);
    CHECK(!dataOf(editor, 5)->diagramShown);
    CHECK(!dataOf(editor, 9)->diagramShown);
    CHECK(!dataOf(editor, 13)->diagramShown);
    CHECK(!dataOf(editor, 14)->inDiagram);
    CHECK(heightOf(editor, 1) > 0.8 * heightOf(editor, 4)); // a visible line of code

    // Plain-text mode: no drawing.
    editor.setMarkdown(QStringLiteral("```mermaid\n") + flowchart + QStringLiteral("\n```\nx"));
    cursorTo(editor, editor.document()->blockCount() - 1);
    CHECK(dataOf(editor, 0)->diagramShown);
    editor.setMarkdownMode(false);
    CHECK(editor.document()->findBlockByNumber(0).userData() == nullptr);
}

TEST_CASE(mermaid_diagrams_are_exported_as_images)
{
    QTemporaryDir dir;
    Export::Options options{QStringLiteral("Diagram"), dir.path(), QFont(), 300, {}};
    const QString note = QStringLiteral("Before\n\n```mermaid\n") + flowchart + QStringLiteral("\n```\n\nAfter\n\n```mermaid\njourney\n```\n");
    std::unique_ptr<QTextDocument> document(Export::document(note, options));
    int images = 0;
    for (QTextBlock block = document->begin(); block.isValid(); block = block.next()) {
        for (auto it = block.begin(); !it.atEnd(); ++it) {
            const QTextImageFormat image = it.fragment().charFormat().toImageFormat();
            if (!image.isValid())
                continue;
            ++images;
            const QImage drawn = document->resource(QTextDocument::ImageResource, QUrl(image.name())).value<QImage>();
            CHECK(!drawn.isNull());
            CHECK(image.width() > 0 && image.width() <= 300.5); // fitted to the page
        }
    }
    CHECK(images == 1);
    const QString text = document->toPlainText();
    CHECK(text.contains(QStringLiteral("Before")) && text.contains(QStringLiteral("After")));
    CHECK(!text.contains(QStringLiteral("-->|yes|")));
    CHECK(text.contains(QStringLiteral("journey"))); // what can't be drawn stays code

    const QString html = dir.filePath(QStringLiteral("note.html"));
    QString error;
    CHECK(Export::toHtml(note, options, html, &error));
    QFile file(html);
    CHECK(file.open(QIODevice::ReadOnly));
    const QByteArray page = file.readAll();
    CHECK(page.contains("data:image/png;base64,"));
    CHECK(!page.contains("mermaid-diagram-"));
    CHECK(Export::toPdf(note, options, dir.filePath(QStringLiteral("note.pdf")), &error));
}
