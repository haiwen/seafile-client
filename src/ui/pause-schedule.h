#ifndef SEAFILE_CLIENT_PAUSE_SCHEDULE_H
#define SEAFILE_CLIENT_PAUSE_SCHEDULE_H

// Header-only helpers for "Pause syncing". The daemon owns the pause and its deadline.

#include <QDateTime>
#include <QLocale>
#include <QSettings>
#include <QString>

namespace pause_schedule {

// Daemon config: "0" enabled, "-1" paused until resumed, otherwise the deadline in epoch seconds.
const char kPauseUntilKey[] = "sync_pause_until";

// QSettings key where earlier clients kept the deadline of a timed pause.
const char kLegacyResumeAtKey[] = "PauseSyncing/resumeAt";

// Reads the effective pause. An older daemon has no such key and only reports on or off.
// Leaves the outputs alone and returns false when the daemon can't be read.
template <typename Rpc>
bool readPause(Rpc *rpc, qint64 *until, bool *daemon_has_deadline)
{
    QString value;
    if (!rpc->isConnected() || rpc->seafileGetConfig(kPauseUntilKey, &value) < 0)
        return false;
    bool ok = false;
    const qint64 parsed = value.toLongLong(&ok);
    if (ok && parsed >= -1) {
        *until = parsed;
        *daemon_has_deadline = true;
        return true;
    }
    bool enabled = true;
    if (rpc->getAutoSync(&enabled) < 0)
        return false;
    *until = enabled ? 0 : -1;
    *daemon_has_deadline = false;
    return true;
}

template <typename Rpc>
bool writePause(Rpc *rpc, qint64 until)
{
    qint64 current = 0;
    bool daemon_has_deadline = false;
    if (!readPause(rpc, &current, &daemon_has_deadline))
        return false;
    if (daemon_has_deadline)
        return rpc->seafileSetConfig(kPauseUntilKey, QString::number(until)) >= 0;
    // An older daemon would store the key without pausing, and could never end a timed pause.
    return until <= 0 && rpc->setAutoSync(until == 0) >= 0;
}

// Hands a pending timed pause from an earlier client to the daemon, unless it is already paused.
// The setting is kept for the next start only if the daemon could not take it.
template <typename Rpc>
void migrateLegacyPause(Rpc *rpc, QSettings *settings, qint64 now)
{
    if (!settings->contains(kLegacyResumeAtKey))
        return;
    const qint64 deadline = settings->value(kLegacyResumeAtKey).toLongLong();
    if (deadline > now) {
        qint64 current = 0;
        bool daemon_has_deadline = false;
        if (!readPause(rpc, &current, &daemon_has_deadline) || !daemon_has_deadline ||
            (current == 0 && !writePause(rpc, deadline))) {
            qWarning("could not hand the pending sync pause to the daemon");
            return;
        }
    }
    settings->remove(kLegacyResumeAtKey);
}

// The next local 08:00 strictly after now.
inline QDateTime untilTomorrow(const QDateTime& now)
{
    const QDateTime today(now.date(), QTime(8, 0));
    return today > now ? today : QDateTime(now.date().addDays(1), QTime(8, 0));
}

// "14:30" for a deadline later today, otherwise prefixed with the weekday, or the date from a week on.
inline QString deadlineText(const QDateTime& deadline, const QDateTime& now,
                            const QLocale& locale = QLocale())
{
    const QString time = locale.toString(deadline.time(), QLocale::ShortFormat);
    if (deadline.date() == now.date())
        return time;
    return locale.toString(deadline.date(), now.daysTo(deadline) < 7 ? "ddd" : "d MMM") + " " + time;
}

} // namespace pause_schedule

#endif // SEAFILE_CLIENT_PAUSE_SCHEDULE_H
