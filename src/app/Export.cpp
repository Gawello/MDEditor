#include "app/Export.h"

#include "editor/EditorTheme.h"
#include "editor/MarkdownEditor.h"
#include "editor/MermaidRenderer.h"

#include <QFile>
#include <QFileInfo>
#include <QBuffer>
#include <QImageReader>
#include <QPageLayout>
#include <QPageSize>
#include <QPainter>
#include <QPdfWriter>
#include <QRegularExpression>
#include <QTextBlock>
#include <QTextCursor>
#include <QTextDocument>
#include <QTextFragment>
#include <QTextImageFormat>
#include <QUrl>

namespace Export {

namespace {

// Images get their width hint (![alt|300](pic.png)) and shrink to fit the page (QTextDocument draws them at
// their own size).
void fitImages(QTextDocument *document, const QString &folder, qreal width, const QHash<QString, int> &hints)
{
    for (QTextBlock block = document->begin(); block.isValid(); block = block.next()) {
        for (auto it = block.begin(); !it.atEnd(); ++it) {
            const QTextFragment fragment = it.fragment();
            QTextImageFormat image = fragment.charFormat().toImageFormat();
            if (!image.isValid())
                continue;
            const QUrl url(image.name());
            const QString path = url.isLocalFile() ? url.toLocalFile()
                                 : QUrl(image.name()).isRelative() ? folder + u'/' + QUrl::fromPercentEncoding(image.name().toUtf8())
                                                                    : QString();
            QSize size = path.isEmpty() ? QSize() : QImageReader(path).size();
            if (!size.isValid()) { // a diagram, in the document's resources
                const QImage drawn = document->resource(QTextDocument::ImageResource, QUrl(image.name())).value<QImage>();
                size = drawn.deviceIndependentSize().toSize();
            }
            if (!size.isValid() || size.width() <= 0)
                continue;
            qreal wanted = hints.value(image.name(), size.width());
            if (width > 0)
                wanted = std::min(wanted, width);
            // Diagrams are drawn at twice their size: always given theirs.
            if (std::abs(wanted - size.width()) < 0.5 && !image.name().startsWith(QLatin1String("mermaid-diagram-")))
                continue;
            image.setWidth(wanted);
            image.setHeight(wanted * size.height() / size.width());
            QTextCursor cursor(document);
            cursor.setPosition(fragment.position());
            cursor.setPosition(fragment.position() + fragment.length(), QTextCursor::KeepAnchor);
            cursor.setCharFormat(image);
        }
    }
}

constexpr auto diagramPrefix = "mermaid-diagram-";

// Diagrams are drawn for paper: dark text on white, whatever the editor's theme.
MermaidRenderer::Style printStyle(const QFont &font)
{
    EditorTheme theme;
    theme.text = QColor(0x22, 0x22, 0x22);
    theme.accent = QColor(0x70, 0x52, 0xd8);
    return MermaidRenderer::styleFor(theme, font, Qt::white);
}

} // namespace

// What QTextDocument can't show: embedded notes go in as their text (one level), callouts become a quote with
// the title in bold, ```mermaid fences an image (drawn into `diagrams`, named by their position in it).
static QString prepare(const QString &markdown, const Options &options, QList<QImage> *diagrams)
{
    static const QRegularExpression fenceOpen(QStringLiteral(R"(^\s{0,3}(`{3,}|~{3,})\s*mermaid\s*$)"),
                                              QRegularExpression::CaseInsensitiveOption);
    static const QRegularExpression embedLine(QStringLiteral(R"(^\s*!\[\[([^\]|]+)(?:\|[^\]]*)?\]\]\s*$)"));
    static const QRegularExpression callout(QStringLiteral(R"(^(\s*(?:>\s*)+)\[!([\w-]+)\][+-]?\s*(.*)$)"));
    QStringList lines = markdown.split(u'\n');
    QStringList result;
    for (qsizetype i = 0; i < lines.size(); ++i) {
        const QString &line = lines[i];
        if (const QRegularExpressionMatch fence = fenceOpen.match(line); fence.hasMatch() && diagrams) {
            const QString marker = fence.captured(1);
            qsizetype close = i + 1;
            while (close < lines.size() && !(lines[close].trimmed().startsWith(marker)
                                             && lines[close].trimmed().count(marker.front()) == lines[close].trimmed().size()))
                ++close;
            if (close < lines.size()) {
                const QImage drawn = MermaidRenderer::image(lines.mid(i + 1, close - i - 1).join(u'\n'),
                                                            printStyle(options.font), 2);
                if (!drawn.isNull()) {
                    QImage image = drawn;
                    image.setDevicePixelRatio(2);
                    diagrams->append(image);
                    result << QString() << QStringLiteral("![diagram](%1%2.png)").arg(QLatin1String(diagramPrefix)).arg(diagrams->size())
                           << QString();
                    i = close;
                    continue;
                }
            }
        }
        if (options.embed) {
            const QRegularExpressionMatch embedded = embedLine.match(line);
            const QString target = embedded.captured(1).trimmed();
            // A note: no extension, or .md (images keep theirs and are left to the image code).
            const QString file = target.section(u'#', 0, 0);
            if (embedded.hasMatch() && (QFileInfo(file).suffix().isEmpty() || MarkdownEditor::isMarkdownFile(file))) {
                const QString text = options.embed(target);
                if (!text.isEmpty()) {
                    result << QString() << text << QString();
                    continue;
                }
            }
        }
        const QRegularExpressionMatch box = callout.match(line);
        if (box.hasMatch()) {
            QString title = box.captured(3).trimmed();
            if (title.isEmpty()) {
                title = box.captured(2);
                title[0] = title[0].toUpper();
            }
            result << box.captured(1) + QStringLiteral("**") + title + QStringLiteral("**");
            continue;
        }
        result << line;
    }
    return result.join(u'\n');
}

QTextDocument *document(const QString &markdown, const Options &options)
{
    // No front matter; [[links]] as text (or links)
    QList<QImage> diagrams;
    QString text = MarkdownEditor::excerpt(prepare(markdown, options, &diagrams), {}, options.links);
    if (!options.title.isEmpty() && !text.trimmed().startsWith(QStringLiteral("# ")))
        text = QStringLiteral("# ") + options.title + QStringLiteral("\n\n") + text;
    auto *document = new QTextDocument;
    document->setDefaultFont(options.font);
    document->setBaseUrl(QUrl::fromLocalFile(options.folder + u'/'));
    document->setMarkdown(text, QTextDocument::MarkdownDialectGitHub);
    for (qsizetype i = 0; i < diagrams.size(); ++i) {
        // After setMarkdown, which clears resources. Looked up by the name resolved against the base URL.
        const QUrl name(QStringLiteral("%1%2.png").arg(QLatin1String(diagramPrefix)).arg(i + 1));
        document->addResource(QTextDocument::ImageResource, document->baseUrl().resolved(name), diagrams[i]);
        document->addResource(QTextDocument::ImageResource, name, diagrams[i]);
    }
    QHash<QString, int> hints; // image -> width asked for
    static const QRegularExpression sized(QStringLiteral(R"(!\[[^\]]*\|(\d+)(?:x\d+)?\]\(([^)\s]+))"));
    for (auto it = sized.globalMatch(text); it.hasNext();) {
        const QRegularExpressionMatch match = it.next();
        hints.insert(match.captured(2), match.captured(1).toInt());
    }
    fitImages(document, options.folder, options.pageWidth, hints);
    return document;
}

bool toPdf(const QString &markdown, const Options &options, const QString &path, QString *error)
{
    QPdfWriter writer(path);
    writer.setPageLayout(QPageLayout(QPageSize(QPageSize::A4), QPageLayout::Portrait, QMarginsF(20, 20, 20, 20),
                                     QPageLayout::Millimeter));
    writer.setResolution(96); // the document's pixels are screen pixels
    writer.setTitle(options.title);
    writer.setCreator(QStringLiteral("MDEditor"));
    Options fitted = options;
    fitted.pageWidth = writer.pageLayout().paintRectPixels(writer.resolution()).width();
    const std::unique_ptr<QTextDocument> document(Export::document(markdown, fitted));
    document->setPageSize(QSizeF(writer.pageLayout().paintRectPixels(writer.resolution()).size()));
    document->print(&writer);
    // QPdfWriter reports nothing: check what landed on disk.
    QFile written(path);
    if (!written.exists() || written.size() == 0) {
        if (error)
            *error = QObject::tr("The file couldn't be written.");
        return false;
    }
    return true;
}

bool toHtml(const QString &markdown, const Options &options, const QString &path, QString *error)
{
    const std::unique_ptr<QTextDocument> document(Export::document(markdown, options));
    QString html = document->toHtml();
    // Diagrams exist only in the document: written into the page.
    for (int i = 1;; ++i) {
        const QString name = QStringLiteral("%1%2.png").arg(QLatin1String(diagramPrefix)).arg(i);
        if (!html.contains(name))
            break;
        const QImage image = document->resource(QTextDocument::ImageResource, QUrl(name)).value<QImage>();
        QByteArray png;
        QBuffer buffer(&png);
        buffer.open(QIODevice::WriteOnly);
        image.save(&buffer, "PNG");
        html.replace(u'"' + name + u'"', QStringLiteral("\"data:image/png;base64,") + QString::fromLatin1(png.toBase64()) + u'"');
    }
    if (!options.title.isEmpty())
        html.replace(QStringLiteral("<head>"), QStringLiteral("<head><title>%1</title>").arg(options.title.toHtmlEscaped()));
    QFile file(path);
    if (!file.open(QIODevice::WriteOnly) || file.write(html.toUtf8()) < 0) {
        if (error)
            *error = file.errorString();
        return false;
    }
    return true;
}

} // namespace Export
