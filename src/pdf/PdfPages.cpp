#include "pdf/PdfPages.h"

#include <QFileInfo>
#include <QPainter>

#include <algorithm>

#ifdef MDEDITOR_HAS_PDF
#include <QPdfDocument>
#endif

namespace PdfPages {

bool isAvailable()
{
#ifdef MDEDITOR_HAS_PDF
    return true;
#else
    return false;
#endif
}

bool isPdf(const QString &path)
{
    return QFileInfo(path).suffix().compare(QStringLiteral("pdf"), Qt::CaseInsensitive) == 0;
}

int pageFromAnchor(const QString &anchor)
{
    const QString text = anchor.trimmed();
    if (!text.startsWith(QStringLiteral("page="), Qt::CaseInsensitive))
        return -1;
    bool ok = false;
    const int page = text.mid(5).section(u'&', 0, 0).toInt(&ok);
    return ok && page >= 1 ? page - 1 : -1;
}

QString splitTarget(const QString &target, int *page)
{
    const qsizetype hash = target.indexOf(u'#');
    const QString path = hash < 0 ? target : target.left(hash);
    if (page)
        *page = hash < 0 ? 0 : std::max(0, pageFromAnchor(target.mid(hash + 1)));
    return path;
}

QImage render(const QString &path, int page, int width)
{
#ifdef MDEDITOR_HAS_PDF
    QPdfDocument document;
    if (document.load(path) != QPdfDocument::Error::None || page < 0 || page >= document.pageCount() || width <= 0)
        return {};
    const QSizeF points = document.pagePointSize(page);
    if (points.isEmpty())
        return {};
    const QSize size(width, std::max(1, int(width * points.height() / points.width())));
    const QImage drawn = document.render(page, size);
    if (drawn.isNull())
        return {};
    // Pages are transparent where nothing is drawn: paper is white.
    QImage paper(drawn.size(), QImage::Format_RGB32);
    paper.fill(Qt::white);
    QPainter painter(&paper);
    painter.drawImage(0, 0, drawn);
    return paper;
#else
    Q_UNUSED(path);
    Q_UNUSED(page);
    Q_UNUSED(width);
    return {};
#endif
}

} // namespace PdfPages
