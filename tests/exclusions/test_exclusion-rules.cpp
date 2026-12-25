#include <QtTest>

#include "exclusion-rules.h"

using namespace ignore_folder;

class TestExclusionRules : public QObject {
    Q_OBJECT
private:
    const QString wt_ = "/lib";
    bool ignored(const QString& rules, const QString& rel) { return isPathIgnored(wt_, rules, rel); }

private slots:
    void decodeKeepsNewlineStyle() {
        DecodedRules d = decodeRules("a/\r\nb\r\n");
        QVERIFY(d.ok);
        QCOMPARE(d.text, QString("a/\nb\n"));
        QCOMPARE(d.eol, QByteArray("\r\n"));
        QCOMPARE(encodeRules(d.text, d.eol), QByteArray("a/\r\nb\r\n"));

        d = decodeRules("# c\n\xc2\xa0x");
        QVERIFY(d.ok);
        QCOMPARE(d.eol, QByteArray("\n"));
        QCOMPARE(encodeRules(d.text, d.eol), QByteArray("# c\n\xc2\xa0x"));
        QVERIFY(decodeRules("").ok);
    }

    void decodeRefusesUnroundtrippableBytes() {
        QVERIFY(!decodeRules("bad\xff\n").ok);
        QVERIFY(!decodeRules(QByteArray("a\0b", 3)).ok);
        QVERIFY(!decodeRules("a\rb\n").ok);
    }

    void validateBounds() {
        QVERIFY(validateRules(wt_, "a/\n*.tmp\n", "\n"));
        QVERIFY(!validateRules(wt_, QString("a") + QChar(0x2028) + "b", "\n"));
        QVERIFY(!validateRules(wt_, "a\rb", "\n"));
        QVERIFY(!validateRules(wt_, QString(QChar(0)), "\n"));
        QVERIFY(!validateRules(wt_, QString(kMaxLineBytes, 'x'), "\n"));
        const QString line = QString(1000, 'x') + "\n";
        QVERIFY(!validateRules(wt_, line.repeated(4300), "\n"));
        QVERIFY(validateRules(wt_, line.repeated(4000), "\n"));
    }

    void globMatchesLikeGPatternSpec() {
        QVERIFY(globMatch("/lib/*.tmp", "/lib/a/b.tmp"));  // '*' crosses '/'
        QVERIFY(globMatch("/lib/a?c", "/lib/abc"));
        QVERIFY(globMatch(QString("/lib/") + "?", QString("/lib/") + QChar(0xd83d) + QChar(0xde00)));
        QVERIFY(!globMatch("/lib/a?c", "/lib/ac"));
        QVERIFY(globMatch("/lib/**", "/lib/"));
        QVERIFY(!globMatch("/lib/[ab]", "/lib/a"));  // brackets are literal
    }

    void previewFolderRules() {
        const QString rules = "# comment\n  node_modules/  \n*/node_modules/\n";
        QVERIFY(ignored(rules, "node_modules/"));
        QVERIFY(ignored(rules, "node_modules/react/index.js"));
        QVERIFY(ignored(rules, "web/app/node_modules/x"));
        QVERIFY(!ignored(rules, "node_modules"));  // a file, not a folder
        QVERIFY(!ignored(rules, "web/node_modules_old/x"));
        QVERIFY(!ignored(rules, "# comment"));
        QVERIFY(!ignored(rules, ""));
    }

    void previewRootOnlyRule() {
        QVERIFY(ignored("build/\n", "build/out.o"));
        QVERIFY(!ignored("build/\n", "src/build/out.o"));
        QVERIFY(ignored("*.log\n", "deep/a.log"));
        QVERIFY(ignored("secret.txt\n", "secret.txt"));
        QVERIFY(!ignored("secret.txt\n", "secret.txt.bak"));
    }

    void previewUsesRawWorktree() {
        // The daemon builds the glob from the worktree path unescaped.
        QVERIFY(isPathIgnored("/l?b", "x\n", "x") == globMatch("/l?b/x", "/l?b/x"));
    }

    void addFolderRulesPreservesText() {
        const QString text = "# keep\ncustom";
        const QString out = addFolderRules(text, { "target", ".venv" });
        QCOMPARE(out, QString("# keep\ncustom\ntarget/\n*/target/\n.venv/\n*/.venv/\n"));
        QCOMPARE(addFolderRules(out, { "target" }), out);
        QCOMPARE(addFolderRules(" target/ \n", { "target" }), QString(" target/ \n*/target/\n"));
        QCOMPARE(addFolderRules("", {}), QString());
    }

    void presetsAreExact() {
        QStringList all;
        for (const Preset& p : developerPresets())
            all << QString(p.name) + ":" + p.folders.join(",");
        QCOMPARE(all, QStringList({ "JavaScript:node_modules,.next,.turbo",
                                    "Python:.venv,__pycache__,.pytest_cache",
                                    "Rust:target", "Apple:DerivedData,.build",
                                    "CMake:CMakeFiles" }));
    }
};

QTEST_GUILESS_MAIN(TestExclusionRules)
#include "test_exclusion-rules.moc"
