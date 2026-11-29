#include "panels/CalendarPanel.h"

#include "notes/NoteIndex.h"

#include <QCalendarWidget>
#include <QTextCharFormat>
#include <QVBoxLayout>

CalendarPanel::CalendarPanel(NoteIndex *index, std::function<QString(const QDate &)> pathFor, QWidget *parent)
    : QWidget(parent)
    , m_index(index)
    , m_pathFor(std::move(pathFor))
    , m_calendar(new QCalendarWidget(this))
{
    m_calendar->setGridVisible(false);
    m_calendar->setVerticalHeaderFormat(QCalendarWidget::NoVerticalHeader);
    m_calendar->setFirstDayOfWeek(QLocale().firstDayOfWeek());
    auto *layout = new QVBoxLayout(this);
    layout->setContentsMargins(4, 4, 4, 4);
    layout->addWidget(m_calendar);
    layout->addStretch();
    connect(m_calendar, &QCalendarWidget::clicked, this, &CalendarPanel::dateActivated);
    connect(m_calendar, &QCalendarWidget::activated, this, &CalendarPanel::dateActivated);
    connect(m_calendar, &QCalendarWidget::currentPageChanged, this, &CalendarPanel::refresh);
    connect(m_index, &NoteIndex::changed, this, [this] {
        if (isVisible())
            refresh();
    });
}

bool CalendarPanel::hasNote(const QDate &date) const
{
    const QString path = m_pathFor(date);
    return !path.isEmpty() && m_index->notes().contains(path);
}

void CalendarPanel::refresh()
{
    // The index knows every note: no disk access here.
    m_calendar->setDateTextFormat(QDate(), QTextCharFormat()); // clears all
    const QDate first(m_calendar->yearShown(), m_calendar->monthShown(), 1);
    QTextCharFormat marked;
    marked.setFontWeight(QFont::Bold);
    marked.setForeground(palette().brush(QPalette::Highlight));
    // The weeks shown around the month too.
    for (QDate day = first.addDays(-7); day < first.addMonths(1).addDays(14); day = day.addDays(1)) {
        if (hasNote(day))
            m_calendar->setDateTextFormat(day, marked);
    }
}

void CalendarPanel::showEvent(QShowEvent *event)
{
    QWidget::showEvent(event);
    refresh();
}
