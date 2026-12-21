#include <QtTest>
#include <QTemporaryDir>

#include "ignore-folder-rule.h"

using namespace ignore_folder;

class TestIgnoreFolderRule : public QObject {
    Q_OBJECT
private:
    QTemporaryDir tmp_;
    QString root_;

    QString mk(const QString& rel) {
        QDir().mkpath(root_ + "/" + rel);
        return root_ + "/" + rel;
    }
    void writeIgnore(const QByteArray& bytes) {
        QFile f(root_ + "/seafile-ignore.txt");
        QVERIFY(f.open(QIODevice::WriteOnly));
        f.write(bytes);
    }
    QByteArray readIgnore() {
        QFile f(root_ + "/seafile-ignore.txt");
        return f.open(QIODevice::ReadOnly) ? f.readAll() : QByteArray("<missing>");
    }
    AppendResult add(const QString& rel) {
        const QString rule = ruleForFolder(root_, root_ + "/" + rel);
        return appendRule(root_, rule, readIgnoreFile(root_));
    }

private slots:
    void init() {
        QVERIFY(tmp_.isValid());
        root_ = QFileInfo(tmp_.path()).canonicalFilePath() + "/lib";
        QDir(root_).removeRecursively();
        QVERIFY(QDir().mkpath(root_));
    }

    void ruleForNestedFolder() {
        mk("a/b c");
        QCOMPARE(ruleForFolder(root_, root_ + "/a/b c"), QString("a/b c/"));
        QCOMPARE(ruleForFolder(root_, root_ + "/a/b c/"), QString("a/b c/"));
        QCOMPARE(ruleForFolder(QDir::toNativeSeparators(root_), root_ + "/a"), QString("a/"));
    }

    void rejectsNonDescendants() {
        mk("a");
        QVERIFY(ruleForFolder(root_, root_).isEmpty());
        QVERIFY(ruleForFolder(root_, root_ + "/missing").isEmpty());
        QVERIFY(ruleForFolder(root_, tmp_.path()).isEmpty());
        QVERIFY(ruleForFolder(root_, root_ + "/../lib/a/..").isEmpty());
        QVERIFY(ruleForFolder(root_ + "x", root_ + "x/a").isEmpty());
        QDir().mkpath(root_ + "2/a");
        QVERIFY(ruleForFolder(root_, root_ + "2/a").isEmpty());
        QVERIFY(ruleForFolder(QString(), root_ + "/a").isEmpty());
        QFile f(root_ + "/file");
        QVERIFY(f.open(QIODevice::WriteOnly));
        f.close();
        QVERIFY(ruleForFolder(root_, root_ + "/file").isEmpty());
    }

    void rejectsUnsafeNames() {
        const QStringList bad = { "star*", "q?", "#hash", " lead", "trail ", "back\\slash",
                                  "new\nline", "cr\rx", "tab\t" };
        for (const QString& name : bad) {
            if (!QDir().mkpath(root_ + "/" + name))
                continue;  // filesystem refuses it; nothing to test
            QVERIFY2(ruleForFolder(root_, root_ + "/" + name).isEmpty(), qPrintable(name));
        }
        mk("ok/#not-first");
        QCOMPARE(ruleForFolder(root_, root_ + "/ok/#not-first"), QString("ok/#not-first/"));
    }

    void rejectsSymlinks() {
        mk("real/inner");
        QVERIFY(QFile::link(root_ + "/real", root_ + "/link"));
        QVERIFY(ruleForFolder(root_, root_ + "/link").isEmpty());
        QVERIFY(ruleForFolder(root_, root_ + "/link/inner").isEmpty());
        QCOMPARE(ruleForFolder(root_, root_ + "/real/inner"), QString("real/inner/"));
    }

    void symlinkedLibraryRootStillWorks() {
        mk("a");
        const QString alias = tmp_.path() + "/alias";
        QFile::remove(alias);
        QVERIFY(QFile::link(root_, alias));
        QCOMPARE(ruleForFolder(alias, alias + "/a"), QString("a/"));
        QCOMPARE(ruleForFolder(alias, root_ + "/a"), QString("a/"));
    }

    void rejectsCaseAlias() {
        mk("Photos");
        if (!QFileInfo::exists(root_ + "/photos"))
            QSKIP("case-sensitive filesystem");
        QVERIFY(ruleForFolder(root_, root_ + "/photos").isEmpty());
    }

    void createsMissingFile() {
        mk("a");
        QCOMPARE(add("a"), Appended);
        QCOMPARE(readIgnore(), QByteArray("a/\n"));
    }

    void preservesBytesAndLf() {
        mk("a");
        writeIgnore("# c\n*.tmp");
        QCOMPARE(add("a"), Appended);
        QCOMPARE(readIgnore(), QByteArray("# c\n*.tmp\na/\n"));
    }

    void preservesCrlf() {
        mk("a");
        writeIgnore("x/\r\n");
        QCOMPARE(add("a"), Appended);
        QCOMPARE(readIgnore(), QByteArray("x/\r\na/\r\n"));
        writeIgnore("x/\r\ny");
        QCOMPARE(add("a"), Appended);
        QCOMPARE(readIgnore(), QByteArray("x/\r\ny\r\na/\r\n"));
    }

    void duplicateIsReported() {
        mk("a");
        writeIgnore("  a/ \r\n");
        QCOMPARE(add("a"), AlreadyListed);
        QCOMPARE(readIgnore(), QByteArray("  a/ \r\n"));
        QVERIFY(hasRule("a/\n", "a/"));
        QVERIFY(!hasRule("a\n#a/\naa/\n", "a/"));
    }

    void concurrentEditIsRefused() {
        mk("a");
        writeIgnore("x/\n");
        const FileState before = readIgnoreFile(root_);
        writeIgnore("x/\ny/\n");
        QCOMPARE(appendRule(root_, "a/", before), Failed);
        QCOMPARE(readIgnore(), QByteArray("x/\ny/\n"));

        QFile::remove(root_ + "/seafile-ignore.txt");
        const FileState missing = readIgnoreFile(root_);
        writeIgnore("");
        QCOMPARE(appendRule(root_, "a/", missing), Failed);
    }

    void symlinkedIgnoreFileIsRefused() {
        mk("a");
        QFile target(tmp_.path() + "/outside.txt");
        QVERIFY(target.open(QIODevice::WriteOnly));
        target.write("keep\n");
        target.close();
        QVERIFY(QFile::link(target.fileName(), root_ + "/seafile-ignore.txt"));
        QVERIFY(!readIgnoreFile(root_).ok);
        FileState forged; forged.ok = true; forged.exists = true; forged.bytes = "keep\n";
        QCOMPARE(appendRule(root_, "a/", forged), Failed);
        QVERIFY(target.open(QIODevice::ReadOnly));
        QCOMPARE(target.readAll(), QByteArray("keep\n"));
        QVERIFY(QFileInfo(root_ + "/seafile-ignore.txt").isSymLink());
    }

    void ignoreFileDirectoryIsRefused() {
        mk("seafile-ignore.txt");
        QVERIFY(!readIgnoreFile(root_).ok);
    }

    void oversizedIgnoreFileIsPreserved() {
        const QByteArray bytes(4 * 1024 * 1024 + 1, 'x');
        writeIgnore(bytes);
        mk("build");
        QVERIFY(!readIgnoreFile(root_).ok);
        QCOMPARE(add("build"), Failed);
        QCOMPARE(readIgnore(), bytes);
    }

    void badRuleIsRefused() {
        QCOMPARE(appendRule(root_, "", readIgnoreFile(root_)), Failed);
        QCOMPARE(appendRule(root_, "a", readIgnoreFile(root_)), Failed);
        QVERIFY(!QFileInfo::exists(root_ + "/seafile-ignore.txt"));
    }
};

QTEST_GUILESS_MAIN(TestIgnoreFolderRule)
#include "test_ignore-folder-rule.moc"
