#include <QtTest>

#include "activity-diagnostics.h"

using namespace activity;

namespace {
LibraryRow row(const QString& name, State state, const QString& status = QString())
{
    LibraryRow r;
    r.id = "id-" + name;
    r.name = name;
    r.status = status;
    r.worktree = "/Users/someone/Seafile/" + name;
    r.state = state;
    return r;
}
}

class TestActivityDiagnostics : public QObject {
    Q_OBJECT
private slots:
    void countsEveryState() {
        const QVector<LibraryRow> rows = {
            row("a", State::Synced), row("b", State::Synced), row("c", State::Syncing),
            row("d", State::Waiting), row("e", State::Error), row("f", State::Disabled),
            row("g", State::Unknown)};
        const Counts c = countRows(rows);
        QCOMPARE(c.total, 7);
        QCOMPARE(c.synced, 2);
        QCOMPARE(c.syncing, 1);
        QCOMPARE(c.waiting, 1);
        QCOMPARE(c.error, 1);
        QCOMPARE(c.disabled, 1);
        QCOMPARE(c.unknown, 1);
        QCOMPARE(countRows({}).total, 0);
    }

    void filterMatchesNameOrStatusCaseInsensitive() {
        const LibraryRow r = row("Photos 2024", State::Error, "permission denied");
        QVERIFY(matchesFilter(r, ""));
        QVERIFY(matchesFilter(r, "   "));
        QVERIFY(matchesFilter(r, "photos"));
        QVERIFY(matchesFilter(r, " 2024 "));
        QVERIFY(matchesFilter(r, "PERMISSION"));
        QVERIFY(!matchesFilter(r, "docs"));
        QVERIFY(!matchesFilter(r, "someone")); // worktree path is not searched
    }

    void ratesAreClampedAndFormatted() {
        QCOMPARE(formatRate(0), QString("0.0 KB/s"));
        QCOMPARE(formatRate(-5), QString("0.0 KB/s"));
        QCOMPARE(formatRate(1536), QString("1.5 KB/s"));
    }

    void diagnosticsHasAggregatesOnly() {
        const QVector<LibraryRow> rows = {
            row("Secret Project", State::Synced), row("Taxes", State::Error, "quota exceeded")};
        const QString text = diagnosticsText(countRows(rows), "9.0.1", 2048, 0, 3);
        QVERIFY(text.contains("Client version: 9.0.1"));
        QVERIFY(text.contains("Libraries: 2"));
        QVERIFY(text.contains("Synced: 1"));
        QVERIFY(text.contains("Error: 1"));
        QVERIFY(text.contains("Recent sync errors: 3"));
        QVERIFY(text.contains("Upload: 2.0 KB/s"));
        QVERIFY(text.contains("Download: 0.0 KB/s"));
        for (const LibraryRow& r : rows) {
            QVERIFY(!text.contains(r.name));
            QVERIFY(!text.contains(r.id));
            QVERIFY(!text.contains(r.worktree));
        }
        QVERIFY(!text.contains("quota"));
        QVERIFY(!text.contains("/Users"));
    }
};

QTEST_GUILESS_MAIN(TestActivityDiagnostics)
#include "test_activity-diagnostics.moc"
