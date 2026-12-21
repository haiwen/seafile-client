#ifndef SEAFILE_CLIENT_PAUSE_SCHEDULE_H
#define SEAFILE_CLIENT_PAUSE_SCHEDULE_H

// Header-only helpers for the tray's timed "Pause syncing" entries.

#include <QDateTime>
#include <QLocale>
#include <QString>

namespace pause_schedule {

// QSettings key holding the resume deadline in seconds since the epoch.
const char kResumeAtKey[] = "PauseSyncing/resumeAt";

// The next local 08:00 strictly after now.
inline QDateTime untilTomorrow(const QDateTime& now)
{
    const QDateTime today(now.date(), QTime(8, 0));
    return today > now ? today : QDateTime(now.date().addDays(1), QTime(8, 0));
}

// "14:30" for a deadline later today, otherwise prefixed with the weekday.
inline QString deadlineText(const QDateTime& deadline, const QDateTime& now,
                            const QLocale& locale = QLocale())
{
    const QString time = locale.toString(deadline.time(), QLocale::ShortFormat);
    if (deadline.date() == now.date())
        return time;
    return locale.toString(deadline.date(), "ddd") + " " + time;
}

} // namespace pause_schedule

#endif // SEAFILE_CLIENT_PAUSE_SCHEDULE_H
