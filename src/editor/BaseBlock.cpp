#include "editor/BaseBlock.h"

#include "markdown/BaseQuery.h"
#include "markdown/Yaml.h"

#include <QCoreApplication>
#include <QDir>
#include <QFontMetricsF>
#include <QHash>
#include <QPainter>

#include <algorithm>

namespace BaseBlock {

namespace {

FilesProvider &provider()
{
    static FilesProvider &p = *new FilesProvider;
    return p;
}

QHash<QString, QPixmap> &cache()
{
    static QHash<QString, QPixmap> &c = *new QHash<QString, QPixmap>;
    return c;
}

constexpr int maxRows = 40;

} // namespace

void setFilesProvider(FilesProvider p)
{
    provider() = std::move(p);
}

const QPixmap &render(const QString &yaml, const QString &notePath, const MermaidRenderer::Style &style, QSizeF available,
                      qreal devicePixelRatio)
{
    static const QPixmap none;
    const Files files = provider() ? provider()() : Files();
    if (!files.context)
        return none;
    const QString key = QString::number(quintptr(files.context.get())) + u'|' + notePath + u'|'
        + QString::number(available.width()) + u'x' + QString::number(available.height()) + u'|'
        + QString::number(devicePixelRatio) + u'|' + style.key() + u'|' + yaml;
    if (const auto found = cache().constFind(key); found != cache().constEnd())
        return *found;
    if (cache().size() > 100)
        cache().clear();

    const auto base = yaml::parse(yaml.toStdU16String());
    if (!base || (base->type != json::Value::Type::Object && base->type != json::Value::Type::Null))
        return *cache().insert(key, QPixmap());
    const bases::Context &context = *files.context;
    const std::u16string relative = QDir(files.root).relativeFilePath(notePath).toStdU16String();
    int self = -1;
    for (size_t i = 0; i < context.files.size(); ++i) {
        if (context.files[i].path == relative)
            self = int(i);
    }
    const bases::ViewResult result = bases::run(*base, 0, context, self);

    // The table: a heading line (the view and the count), the column labels, the rows.
    const QFontMetricsF metrics(style.font);
    QFont bold = style.font;
    bold.setBold(true);
    const QFontMetricsF boldMetrics(bold);
    const qreal row = metrics.height() + 8;
    const size_t columns = result.columns.size();
    std::vector<std::vector<QString>> cells;
    std::vector<qreal> widths(columns, 0);
    for (size_t c = 0; c < columns; ++c)
        widths[c] = boldMetrics.horizontalAdvance(QString::fromStdU16String(result.columns[c].label));
    int shown = 0;
    for (const bases::Group &group : result.groups) {
        for (const bases::Row &r : group.rows) {
            if (shown++ >= maxRows)
                break;
            std::vector<QString> line;
            for (size_t c = 0; c < columns; ++c) {
                QString text = QString::fromStdU16String(bases::display(r.cells[c], context));
                if (result.columns[c].id == u"file.name" && context.files[size_t(r.file)].ext == u"md")
                    text = QString::fromStdU16String(context.files[size_t(r.file)].basename);
                widths[c] = std::max(widths[c], std::min<qreal>(metrics.horizontalAdvance(text), 260));
                line.push_back(text);
            }
            cells.push_back(std::move(line));
        }
    }
    qreal width = 0;
    for (qreal &w : widths) {
        w += 20;
        width += w;
    }
    const QString heading = QString::fromStdU16String(result.name) + QStringLiteral(" · ")
        + QCoreApplication::translate("BaseBlock", "%n result(s)", nullptr, result.total);
    width = std::max(width, boldMetrics.horizontalAdvance(heading) + 24);
    const bool more = result.total > int(cells.size());
    const qreal height = row * qreal(cells.size() + 2 + (more ? 1 : 0)) + 4;
    const qreal scale = std::min({1.0, available.width() / width, available.height() / height});

    QImage image((QSizeF(width, height) * scale * devicePixelRatio).toSize().expandedTo(QSize(1, 1)), QImage::Format_ARGB32_Premultiplied);
    image.fill(Qt::transparent);
    image.setDevicePixelRatio(devicePixelRatio);
    {
        QPainter painter(&image);
        painter.setRenderHint(QPainter::Antialiasing);
        painter.scale(scale, scale);
        painter.setPen(QPen(style.groupBorder, 1));
        painter.setBrush(style.background);
        painter.drawRoundedRect(QRectF(0.5, 0.5, width - 1, height - 1), 6, 6);
        painter.setFont(bold);
        painter.setPen(style.text);
        painter.drawText(QRectF(10, 0, width - 20, row), Qt::AlignLeft | Qt::AlignVCenter, heading);
        painter.fillRect(QRectF(1, row, width - 2, row), style.groupFill);
        qreal x = 0;
        for (size_t c = 0; c < columns; ++c) {
            painter.drawText(QRectF(x + 10, row, widths[c] - 20, row), Qt::AlignLeft | Qt::AlignVCenter,
                             boldMetrics.elidedText(QString::fromStdU16String(result.columns[c].label), Qt::ElideRight, widths[c] - 20));
            x += widths[c];
        }
        painter.setFont(style.font);
        QColor grid = style.groupBorder;
        grid.setAlphaF(0.5f);
        for (size_t r = 0; r < cells.size(); ++r) {
            const qreal top = row * qreal(r + 2);
            painter.setPen(QPen(grid, 1));
            painter.drawLine(QPointF(1, top), QPointF(width - 1, top));
            x = 0;
            for (size_t c = 0; c < columns; ++c) {
                const bool link = result.columns[c].id == u"file.name" || result.columns[c].id == u"file.basename";
                painter.setPen(link ? style.accent : style.text);
                painter.drawText(QRectF(x + 10, top, widths[c] - 20, row), Qt::AlignLeft | Qt::AlignVCenter,
                                 metrics.elidedText(cells[r][c], Qt::ElideRight, widths[c] - 20));
                x += widths[c];
            }
        }
        if (more) {
            painter.setPen(style.line);
            painter.drawText(QRectF(10, row * qreal(cells.size() + 2), width - 20, row), Qt::AlignLeft | Qt::AlignVCenter,
                             QCoreApplication::translate("BaseBlock", "… and %n more", nullptr, result.total - int(cells.size())));
        }
    }
    return *cache().insert(key, QPixmap::fromImage(image));
}

} // namespace BaseBlock
