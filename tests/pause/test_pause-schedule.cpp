#include <QtTest>

#include "pause-schedule.h"

using namespace pause_schedule;

// Stands in for SeafileRpcClient. A null config value means the key is missing.
struct FakeDaemon {
    bool connected = true;
    bool fail_reads = false;
    bool fail_writes = false;
    QString config;
    bool auto_sync = true;
    int config_writes = 0;

    bool isConnected() const { return connected; }
    int seafileGetConfig(const QString& key, QString *value) {
        if (fail_reads || key != "sync_pause_until")
            return -1;
        *value = config;
        return 0;
    }
    int seafileSetConfig(const QString& key, const QString& value) {
        config_writes++;
        if (fail_writes || key != "sync_pause_until")
            return -1;
        config = value;
        return 0;
    }
    int getAutoSync(bool *enabled) {
        *enabled = auto_sync;
        return fail_reads ? -1 : 0;
    }
    int setAutoSync(bool enabled) {
        if (fail_writes)
            return -1;
        auto_sync = enabled;
        return 0;
    }
};

class TestPauseSchedule : public QObject {
    Q_OBJECT
private:
    static constexpr qint64 kNow = 1800000000;

    static qint64 pauseOf(FakeDaemon *daemon) {
        qint64 until = -99;
        bool has_deadline;
        readPause(daemon, &until, &has_deadline);
        return until;
    }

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
        QCOMPARE(deadlineText(at(26, 8, 0), at(20, 22, 0), c), QString("Sat 08:00"));
        QCOMPARE(deadlineText(at(27, 8, 0), at(20, 22, 0), c), QString("27 Dec 08:00"));
    }

    void readFollowsDaemon() {
        FakeDaemon daemon;
        for (const qint64 until : {qint64(0), qint64(-1), kNow, qint64(1) << 33}) {
            daemon.config = QString::number(until);
            QCOMPARE(pauseOf(&daemon), until);
        }
    }

    void failedReadKeepsState() {
        FakeDaemon daemon;
        daemon.config = "0";
        daemon.fail_reads = true;
        QCOMPARE(pauseOf(&daemon), qint64(-99));
        daemon.fail_reads = false;
        daemon.connected = false;
        QCOMPARE(pauseOf(&daemon), qint64(-99));
        QVERIFY(!writePause(&daemon, -1));
        QCOMPARE(daemon.config_writes, 0);
    }

    void writeReportsFailure() {
        FakeDaemon daemon;
        daemon.config = "0";
        QVERIFY(writePause(&daemon, kNow));
        QCOMPARE(daemon.config, QString::number(kNow));
        QVERIFY(writePause(&daemon, -1));
        QCOMPARE(daemon.config, QString("-1"));
        daemon.fail_writes = true;
        QVERIFY(!writePause(&daemon, 0));
        QCOMPARE(pauseOf(&daemon), qint64(-1));
    }

    void olderDaemonOnlySwitchesOnAndOff_data() {
        QTest::addColumn<QString>("config");
        QTest::newRow("missing") << QString();
        QTest::newRow("empty") << QString("");
        QTest::newRow("malformed") << QString("soon");
        QTest::newRow("out of range") << QString("-2");
    }

    void olderDaemonOnlySwitchesOnAndOff() {
        QFETCH(QString, config);
        FakeDaemon daemon;
        daemon.config = config;
        QCOMPARE(pauseOf(&daemon), qint64(0));
        QVERIFY(writePause(&daemon, -1));
        QCOMPARE(pauseOf(&daemon), qint64(-1));
        QVERIFY(writePause(&daemon, 0));
        QCOMPARE(pauseOf(&daemon), qint64(0));
        QVERIFY(!writePause(&daemon, kNow));
        QVERIFY(daemon.auto_sync);
        QCOMPARE(daemon.config_writes, 0);
    }

    void legacyPauseMigratesOnce_data() {
        QTest::addColumn<qint64>("saved");
        QTest::addColumn<QString>("before");
        QTest::addColumn<bool>("fail_writes");
        QTest::addColumn<QString>("after");
        QTest::addColumn<bool>("kept");
        const QString later = QString::number(kNow + 60);
        QTest::newRow("pending") << kNow + 60 << "0" << false << later << false;
        QTest::newRow("expired") << kNow << "0" << false << "0" << false;
        QTest::newRow("newer indefinite pause") << kNow + 60 << "-1" << false << "-1" << false;
        QTest::newRow("newer timed pause")
            << kNow + 60 << QString::number(kNow + 5) << false << QString::number(kNow + 5) << false;
        QTest::newRow("write failed") << kNow + 60 << "0" << true << "0" << true;
        QTest::newRow("older daemon") << kNow + 60 << QString() << false << QString() << true;
    }

    void legacyPauseMigratesOnce() {
        QFETCH(qint64, saved);
        QFETCH(QString, before);
        QFETCH(bool, fail_writes);
        QFETCH(QString, after);
        QFETCH(bool, kept);
        QTemporaryDir dir;
        QSettings settings(dir.filePath("client.ini"), QSettings::IniFormat);
        settings.setValue("PauseSyncing/resumeAt", saved);
        FakeDaemon daemon;
        daemon.config = before;
        daemon.fail_writes = fail_writes;

        migrateLegacyPause(&daemon, &settings, kNow);
        QCOMPARE(daemon.config, after);
        QCOMPARE(settings.contains("PauseSyncing/resumeAt"), kept);

        if (!kept) {
            daemon.config = "0";
            migrateLegacyPause(&daemon, &settings, kNow);
            QCOMPARE(daemon.config, QString("0"));
        }
    }
};

QTEST_GUILESS_MAIN(TestPauseSchedule)
#include "test_pause-schedule.moc"
