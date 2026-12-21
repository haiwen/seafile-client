#include <QtTest>
#include <QTemporaryDir>

#include "manage-exclusions-dialog.h"

class TestManageExclusionsDialog : public QObject {
    Q_OBJECT
private:
    QTemporaryDir tmp_;
    QString root_;

    QString ignorePath() const { return root_ + "/seafile-ignore.txt"; }
    void writeIgnore(const QByteArray& bytes) {
        QFile f(ignorePath());
        QVERIFY(f.open(QIODevice::WriteOnly));
        f.write(bytes);
    }
    QByteArray readIgnore() {
        QFile f(ignorePath());
        return f.open(QIODevice::ReadOnly) ? f.readAll() : QByteArray("<missing>");
    }

private slots:
    void init() {
        QVERIFY(tmp_.isValid());
        root_ = QFileInfo(tmp_.path()).canonicalFilePath() + "/lib";
        QDir(root_).removeRecursively();
        QFile::remove(tmp_.path() + "/outside.txt");
        QVERIFY(QDir().mkpath(root_));
    }

    void layoutAndDefaults() {
        ManageExclusionsDialog d(root_);
        QVERIFY(d.isLoaded());
        QCOMPARE(d.windowTitle(), QString("Manage exclusions"));
        QVERIFY(d.isSizeGripEnabled());
        QCOMPARE(d.preset_boxes_.size(), 5);
        for (QCheckBox *b : d.preset_boxes_)
            QVERIFY(!b->isChecked());
        QVERIFY(!d.add_button_->isEnabled());
        QVERIFY(d.findChild<QGroupBox*>()->title() == "Developer presets");
        QVERIFY(d.buttons_->button(QDialogButtonBox::Save)->isEnabled());
    }

    void presetsAppendIntoEditorOnly() {
        writeIgnore("# mine\r\ncustom/\r\n");
        ManageExclusionsDialog d(root_);
        d.preset_boxes_[2]->setChecked(true);  // Rust
        QVERIFY(d.add_button_->isEnabled());
        d.add_button_->click();
        QCOMPARE(d.rulesText(), QString("# mine\ncustom/\ntarget/\n*/target/\n"));
        QCOMPARE(readIgnore(), QByteArray("# mine\r\ncustom/\r\n"));
        d.add_button_->click();
        QCOMPARE(d.rulesText(), QString("# mine\ncustom/\ntarget/\n*/target/\n"));
        QVERIFY(d.save());
        QCOMPARE(readIgnore(), QByteArray("# mine\r\ncustom/\r\ntarget/\r\n*/target/\r\n"));
    }

    void previewFollowsEditor() {
        ManageExclusionsDialog d(root_);
        d.path_edit_->setText("web/node_modules/x.js");
        QCOMPARE(d.result_label_->text(), QString("Included"));
        d.preset_boxes_[0]->setChecked(true);
        d.add_button_->click();
        QCOMPARE(d.result_label_->text(), QString("Ignored"));
        d.path_edit_->clear();
        QVERIFY(d.result_label_->text().isEmpty());
    }

    void burstRuleStopsAtPresetFolder() {
        QVERIFY(QDir().mkpath(root_ + "/web/node_modules/pkg/lib"));
        QVERIFY(QDir().mkpath(root_ + "/photos/2026"));
        QCOMPARE(ignore_folder::suggestedBurstRule(root_, "web/node_modules/pkg/lib"), QString("web/node_modules/"));
        QCOMPARE(ignore_folder::suggestedBurstRule(root_, "photos/2026"), QString("photos/2026/"));
        QVERIFY(ignore_folder::suggestedBurstRule(root_, ".").isEmpty());
        QVERIFY(ignore_folder::suggestedBurstRule(root_, "").isEmpty());
        QVERIFY(ignore_folder::suggestedBurstRule(root_, "gone/away").isEmpty());
        QVERIFY(ignore_folder::suggestedBurstRule(root_, "../outside").isEmpty());
    }

    void suggestedRuleIsSelectedButNotSaved() {
        writeIgnore("custom/");
        ManageExclusionsDialog d(root_);
        d.suggestRule("web/node_modules/");
        QCOMPARE(d.rulesText(), QString("custom/\nweb/node_modules/\n"));
        QCOMPARE(d.editor_->textCursor().selectedText(), QString("web/node_modules/"));
        QCOMPARE(d.path_edit_->text(), QString("web/node_modules/"));
        QCOMPARE(d.result_label_->text(), QString("Ignored"));
        QCOMPARE(readIgnore(), QByteArray("custom/"));
        d.suggestRule("web/node_modules/");
        d.suggestRule("");
        QCOMPARE(d.rulesText(), QString("custom/\nweb/node_modules/\n"));
        QVERIFY(d.save());
        QCOMPARE(readIgnore(), QByteArray("custom/\nweb/node_modules/\n"));
    }

    void unchangedSaveDoesNotCreateFile() {
        ManageExclusionsDialog d(root_);
        QVERIFY(d.save());
        QVERIFY(!QFileInfo::exists(ignorePath()));
    }

    void concurrentEditIsRefused() {
        writeIgnore("a/\n");
        ManageExclusionsDialog d(root_);
        writeIgnore("a/\nb/\n");
        d.editor_->setPlainText("c/\n");
        QVERIFY(!d.save());
        QCOMPARE(readIgnore(), QByteArray("a/\nb/\n"));
    }

    void invalidTextIsRefused() {
        writeIgnore("a/\n");
        ManageExclusionsDialog d(root_);
        d.editor_->setPlainText(QString(ignore_folder::kMaxLineBytes, 'x'));
        QVERIFY(!d.save());
        QCOMPARE(readIgnore(), QByteArray("a/\n"));
    }

    void unreadableFilesDisableEditing() {
        writeIgnore("bad\xff\n");
        ManageExclusionsDialog bad(root_);
        QVERIFY(!bad.isLoaded());
        QVERIFY(bad.editor_->isReadOnly());
        QVERIFY(!bad.buttons_->button(QDialogButtonBox::Save)->isEnabled());
        QVERIFY(!bad.save());
        QCOMPARE(readIgnore(), QByteArray("bad\xff\n"));

        writeIgnore(QByteArray(ignore_folder::kMaxFileBytes + 1, 'x'));
        QVERIFY(!ManageExclusionsDialog(root_).isLoaded());

        QVERIFY(!ManageExclusionsDialog(root_ + "/missing").isLoaded());
    }

    void symlinkedIgnoreFileIsRefused() {
        QFile target(tmp_.path() + "/outside.txt");
        QVERIFY(target.open(QIODevice::WriteOnly));
        target.write("keep\n");
        target.close();
        QVERIFY(QFile::link(target.fileName(), ignorePath()));
        ManageExclusionsDialog d(root_);
        QVERIFY(!d.isLoaded());
        QVERIFY(!d.save());
        QVERIFY(target.open(QIODevice::ReadOnly));
        QCOMPARE(target.readAll(), QByteArray("keep\n"));
    }

    void libraryReplacedAfterOpenIsRefused() {
        ManageExclusionsDialog d(root_);
        d.editor_->setPlainText("a/\n");
        QDir(root_).removeRecursively();
        QVERIFY(!d.save());
        QVERIFY(!QFileInfo::exists(ignorePath()));
    }
};

QTEST_MAIN(TestManageExclusionsDialog)
#include "test_manage-exclusions-dialog.moc"
