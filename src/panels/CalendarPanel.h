#pragma once

#include <QDate>
#include <QWidget>

#include <functional>

class NoteIndex;
class QCalendarWidget;

// A month calendar for daily notes (the Calendar community plugin, which Obsidian users mostly install): days that
// have a daily note are bold, a click opens that day's note, creating it if needed.
class CalendarPanel : public QWidget {
    Q_OBJECT

public:
    // `pathFor`: the daily note of a date (settings: folder and format).
    CalendarPanel(NoteIndex *index, std::function<QString(const QDate &)> pathFor, QWidget *parent = nullptr);

    void refresh(); // marks the shown month's days that have notes
    QCalendarWidget *calendar() const { return m_calendar; }
    bool hasNote(const QDate &date) const;

signals:
    void dateActivated(const QDate &date);

protected:
    void showEvent(QShowEvent *event) override;

private:
    NoteIndex *m_index;
    std::function<QString(const QDate &)> m_pathFor;
    QCalendarWidget *m_calendar;
};
