#include <QtTest>

#include "pause-schedule.h"

using namespace pause_schedule;

class TestPauseSchedule : public QObject {
    Q_OBJECT
private:
    static QDateTime at(int day, int h, int m) { return QDateTime(QDate(2026, 12, day), QTime(h, m)); }

private slots:
    void untilTomorrowIsNextEightAm() {
        QCOMPARE(untilTomorrow(at(20, 14, 30)), at(21, 8, 0));
        QCOMPARE(untilTomorrow(at(20, 3, 0)), at(20, 8, 0));
        QCOMPARE(untilTomorrow(at(20, 8, 0)), at(21, 8, 0));
        QCOMPARE(untilTomorrow(at(31, 23, 59)), QDateTime(QDate(2027, 1, 1), QTime(8, 0)));
    }

    void deadlineTextShowsDayOnlyWhenNotToday() {
        const QLocale c = QLocale(QLocale::English, QLocale::UnitedKingdom);
        QCOMPARE(deadlineText(at(20, 14, 30), at(20, 14, 15), c), QString("14:30"));
        QCOMPARE(deadlineText(at(21, 8, 0), at(20, 22, 0), c), QString("Mon 08:00"));
    }
};

QTEST_GUILESS_MAIN(TestPauseSchedule)
#include "test_pause-schedule.moc"
