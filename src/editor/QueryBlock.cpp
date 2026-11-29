#include "editor/QueryBlock.h"

#include <QCoreApplication>
#include <QFontMetricsF>
#include <QHash>
#include <QPainter>

#include <algorithm>

namespace QueryBlock {

namespace {

ResultsProvider &provider()
{
    static ResultsProvider &p = *new ResultsProvider;
    return p;
}

QHash<QString, QPixmap> &cache()
{
    static QHash<QString, QPixmap> &c = *new QHash<QString, QPixmap>;
    return c;
}

constexpr int maxFiles = 20;
constexpr int maxLines = 3;

} // namespace

void setResultsProvider(ResultsProvider p)
{
    provider() = std::move(p);
}

void clearCache()
{
    cache().clear();
}

const QPixmap &render(const QString &source, const MermaidRenderer::Style &style, QSizeF available, qreal devicePixelRatio)
{
    static const QPixmap none;
    const QString query = source.trimmed();
    if (query.isEmpty() || !provider())
        return none;
    const std::optional<QList<Result>> results = provider()(query);
    if (!results)
        return none; // still searching: the code shows meanwhile
    const QString key = QString::number(available.width()) + u'x' + QString::number(available.height()) + u'|'
        + QString::number(devicePixelRatio) + u'|' + style.key() + u'|' + query;
    if (const auto found = cache().constFind(key); found != cache().constEnd())
        return *found;

    const QFontMetricsF metrics(style.font);
    QFont bold = style.font;
    bold.setBold(true);
    QFont small = style.font;
    small.setPointSizeF(style.font.pointSizeF() * 0.9);
    const QFontMetricsF smallMetrics(small);
    const qreal row = metrics.height() + 6;
    const qreal lineRow = smallMetrics.height() + 2;
    const QString heading = QCoreApplication::translate("QueryBlock", "Search: %1").arg(query) + QStringLiteral(" · ")
        + QCoreApplication::translate("QueryBlock", "%n file(s)", nullptr, int(results->size()));
    qreal width = std::max<qreal>(360, QFontMetricsF(bold).horizontalAdvance(heading) + 24);
    qreal height = row + 8;
    const int shown = std::min<int>(maxFiles, int(results->size()));
    for (int i = 0; i < shown; ++i) {
        const Result &r = (*results)[i];
        height += row + lineRow * std::min<int>(maxLines, int(r.lines.size()));
        for (const QString &line : r.lines.mid(0, maxLines))
            width = std::max(width, std::min<qreal>(smallMetrics.horizontalAdvance(line.trimmed()) + 40, 700));
    }
    if (results->isEmpty() || int(results->size()) > shown)
        height += row;
    height += 6;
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
        painter.drawText(QRectF(12, 4, width - 24, row), Qt::AlignLeft | Qt::AlignVCenter,
                         QFontMetricsF(bold).elidedText(heading, Qt::ElideRight, width - 24));
        qreal y = row + 8;
        for (int i = 0; i < shown; ++i) {
            const Result &r = (*results)[i];
            painter.setFont(style.font);
            painter.setPen(style.accent);
            painter.drawText(QRectF(12, y, width - 80, row), Qt::AlignLeft | Qt::AlignVCenter, r.name);
            painter.setPen(style.line);
            if (r.matches > 0)
                painter.drawText(QRectF(width - 70, y, 58, row), Qt::AlignRight | Qt::AlignVCenter, QString::number(r.matches));
            y += row;
            painter.setFont(small);
            painter.setPen(style.text);
            for (const QString &line : r.lines.mid(0, maxLines)) {
                painter.drawText(QRectF(28, y, width - 40, lineRow), Qt::AlignLeft | Qt::AlignVCenter,
                                 smallMetrics.elidedText(line.trimmed(), Qt::ElideRight, width - 40));
                y += lineRow;
            }
        }
        painter.setFont(style.font);
        painter.setPen(style.line);
        if (results->isEmpty())
            painter.drawText(QRectF(12, y, width - 24, row), Qt::AlignLeft | Qt::AlignVCenter,
                             QCoreApplication::translate("QueryBlock", "No matches"));
        else if (int(results->size()) > shown)
            painter.drawText(QRectF(12, y, width - 24, row), Qt::AlignLeft | Qt::AlignVCenter,
                             QCoreApplication::translate("QueryBlock", "… and %n more file(s)", nullptr, int(results->size()) - shown));
    }
    if (cache().size() > 100)
        cache().clear();
    return *cache().insert(key, QPixmap::fromImage(image));
}

} // namespace QueryBlock
