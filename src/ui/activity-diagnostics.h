#ifndef SEAFILE_CLIENT_ACTIVITY_DIAGNOSTICS_H
#define SEAFILE_CLIENT_ACTIVITY_DIAGNOSTICS_H

// Header-only, QtCore-only helpers behind the "Activity and diagnostics"
// dialog, kept free of app/daemon headers so tests/activity can build them.

#include <QString>
#include <QStringList>
#include <QVector>

namespace activity {

enum class State { Synced, Syncing, Waiting, Error, Disabled, Unknown };

struct LibraryRow {
    QString id;
    QString name;
    QString status;
    QString worktree;
    qint64 last_sync = 0;
    State state = State::Unknown;
};

struct Counts {
    int total = 0, synced = 0, syncing = 0, waiting = 0, error = 0, disabled = 0, unknown = 0;
};

inline Counts countRows(const QVector<LibraryRow>& rows)
{
    Counts c;
    for (const LibraryRow& r : rows) {
        ++c.total;
        switch (r.state) {
        case State::Synced: ++c.synced; break;
        case State::Syncing: ++c.syncing; break;
        case State::Waiting: ++c.waiting; break;
        case State::Error: ++c.error; break;
        case State::Disabled: ++c.disabled; break;
        case State::Unknown: ++c.unknown; break;
        }
    }
    return c;
}

inline bool matchesFilter(const LibraryRow& row, const QString& filter)
{
    const QString f = filter.trimmed();
    return f.isEmpty() || row.name.contains(f, Qt::CaseInsensitive)
        || row.status.contains(f, Qt::CaseInsensitive);
}

inline QString formatRate(qint64 bytes_per_sec)
{
    return QString::number(qMax<qint64>(0, bytes_per_sec) / 1024.0, 'f', 1) + " KB/s";
}

// Only aggregate numbers and the client version: never names, ids or paths.
inline QString diagnosticsText(const Counts& c, const QString& version,
                               qint64 up_rate, qint64 down_rate, int recent_errors)
{
    QStringList lines;
    lines << QString("Client version: %1").arg(version)
          << QString("Libraries: %1").arg(c.total)
          << QString("Synced: %1").arg(c.synced)
          << QString("Syncing: %1").arg(c.syncing)
          << QString("Waiting: %1").arg(c.waiting)
          << QString("Error: %1").arg(c.error)
          << QString("Disabled: %1").arg(c.disabled)
          << QString("Unknown: %1").arg(c.unknown)
          << QString("Recent sync errors: %1").arg(recent_errors)
          << QString("Upload: %1").arg(formatRate(up_rate))
          << QString("Download: %1").arg(formatRate(down_rate));
    return lines.join('\n') + '\n';
}

} // namespace activity

#endif // SEAFILE_CLIENT_ACTIVITY_DIAGNOSTICS_H
