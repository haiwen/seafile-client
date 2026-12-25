#ifndef SEAFILE_CLIENT_MANAGE_EXCLUSIONS_DIALOG_H
#define SEAFILE_CLIENT_MANAGE_EXCLUSIONS_DIALOG_H

// Header-only (no Q_OBJECT, so no moc entry needed) editor for a library's
// seafile-ignore.txt.

#include <QCheckBox>
#include <QCoreApplication>
#include <QDialog>
#include <QDialogButtonBox>
#include <QFontDatabase>
#include <QGridLayout>
#include <QGroupBox>
#include <QLabel>
#include <QLineEdit>
#include <QList>
#include <QMessageBox>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QTextBlock>
#include <QTextCursor>
#include <QVBoxLayout>

#include "exclusion-rules.h"

class ManageExclusionsDialog : public QDialog {
    Q_DECLARE_TR_FUNCTIONS(ManageExclusionsDialog)
public:
    explicit ManageExclusionsDialog(const QString& worktree, QWidget *parent = nullptr)
        : QDialog(parent),
          worktree_(worktree),
          root_(ignore_folder::canonicalRoot(worktree))
    {
        if (!root_.isEmpty())
            state_ = ignore_folder::readIgnoreFile(root_);
        decoded_ = ignore_folder::decodeRules(state_.bytes);
        loaded_ = state_.ok && decoded_.ok;

        setWindowTitle(tr("Manage exclusions"));
        setSizeGripEnabled(true);
        resize(560, 560);

        auto *layout = new QVBoxLayout(this);

        auto *rules_label = new QLabel(tr("Library rules"), this);
        editor_ = new QPlainTextEdit(this);
        editor_->setFont(QFontDatabase::systemFont(QFontDatabase::FixedFont));
        editor_->setLineWrapMode(QPlainTextEdit::NoWrap);
        editor_->setTabChangesFocus(true);
        editor_->setPlainText(decoded_.text);
        editor_->setReadOnly(!loaded_);
        rules_label->setBuddy(editor_);
        auto *hint = new QLabel(tr("One pattern per line. Existing server files are kept. "
                                   "Rules may sync to other devices."), this);
        hint->setWordWrap(true);
        layout->addWidget(rules_label);
        layout->addWidget(editor_, 1);
        layout->addWidget(hint);

        auto *presets = new QGroupBox(tr("Developer presets"), this);
        auto *grid = new QGridLayout(presets);
        const QVector<ignore_folder::Preset> list = ignore_folder::developerPresets();
        for (int i = 0; i < list.size(); i++) {
            auto *box = new QCheckBox(
                tr(list[i].name) + " (" + list[i].folders.join(", ") + ")", presets);
            box->setChecked(false);
            box->setEnabled(loaded_);
            grid->addWidget(box, i / 2, i % 2);
            preset_boxes_ << box;
            preset_folders_ << list[i].folders;
        }
        add_button_ = new QPushButton(tr("Add selected patterns"), presets);
        add_button_->setEnabled(false);
        grid->addWidget(add_button_, (list.size() + 1) / 2, 0, 1, 2, Qt::AlignLeft);
        layout->addWidget(presets);

        auto *test_label = new QLabel(tr("Test a path"), this);
        path_edit_ = new QLineEdit(this);
        path_edit_->setPlaceholderText(tr("Library rules only. End folder paths with a slash."));
        test_label->setBuddy(path_edit_);
        result_label_ = new QLabel(this);
        result_label_->setAccessibleName(tr("Test result"));
        auto *test_row = new QHBoxLayout;
        test_row->addWidget(test_label);
        test_row->addWidget(path_edit_, 1);
        test_row->addWidget(result_label_);
        layout->addLayout(test_row);

        buttons_ = new QDialogButtonBox(QDialogButtonBox::Save | QDialogButtonBox::Cancel, this);
        buttons_->button(QDialogButtonBox::Save)->setEnabled(loaded_);
        layout->addWidget(buttons_);

        for (QCheckBox *box : preset_boxes_)
            connect(box, &QCheckBox::toggled, this, [this] { updatePresetButton(); });
        connect(add_button_, &QPushButton::clicked, this, [this] { addSelectedPatterns(); });
        connect(editor_, &QPlainTextEdit::textChanged, this, [this] { updatePreview(); });
        connect(path_edit_, &QLineEdit::textChanged, this, [this] { updatePreview(); });
        connect(buttons_, &QDialogButtonBox::accepted, this, [this] { onSave(); });
        connect(buttons_, &QDialogButtonBox::rejected, this, &QDialog::reject);
    }

    bool isLoaded() const { return loaded_; }

    static QString errorText() { return tr("Could not save exclusions. Check the rules and reopen the dialog."); }

    // QTextBlock::text() keeps characters toPlainText() would rewrite (nbsp).
    QString rulesText() const
    {
        QStringList lines;
        for (QTextBlock b = editor_->document()->begin(); b.isValid(); b = b.next())
            lines << b.text();
        return lines.join('\n');
    }

    // Writes the editor's text, refusing if the file or library moved since
    // the dialog opened, or if the text would not read back as written.
    bool save()
    {
        if (!loaded_ || ignore_folder::canonicalRoot(worktree_) != root_)
            return false;
        const QString text = rulesText();
        if (!ignore_folder::validateRules(worktree_, text, decoded_.eol))
            return false;
        const QByteArray out = ignore_folder::encodeRules(text, decoded_.eol);
        if (out == state_.bytes && (state_.exists || out.isEmpty()))
            return ignore_folder::readIgnoreFile(root_) == state_;
        return ignore_folder::writeIgnoreFile(root_, out, state_);
    }

    // Public so tests can drive the dialog without a running applet.
    QPlainTextEdit *editor_;
    QList<QCheckBox*> preset_boxes_;
    QPushButton *add_button_;
    QLineEdit *path_edit_;
    QLabel *result_label_;
    QDialogButtonBox *buttons_;

    void addSelectedPatterns()
    {
        QStringList folders;
        for (int i = 0; i < preset_boxes_.size(); i++) {
            if (preset_boxes_[i]->isChecked())
                folders << preset_folders_[i];
        }
        const QString text = rulesText();
        const QString next = ignore_folder::addFolderRules(text, folders);
        if (next == text)
            return;
        // Append through the cursor so the edit stays undoable.
        QTextCursor cursor(editor_->document());
        cursor.movePosition(QTextCursor::End);
        cursor.insertText(next.mid(text.size()));
        editor_->setTextCursor(cursor);
    }

    // Appends rule unsaved and selects it, so nothing changes until Save.
    void suggestRule(const QString& rule)
    {
        if (!loaded_ || rule.isEmpty())
            return;
        path_edit_->setText(rule);
        const QString text = rulesText();
        if (ignore_folder::hasRule(text.toUtf8(), rule))
            return;
        QTextCursor cursor(editor_->document());
        cursor.movePosition(QTextCursor::End);
        if (!text.isEmpty() && !text.endsWith('\n'))
            cursor.insertText("\n");
        const int start = cursor.position();
        cursor.insertText(rule + "\n");
        cursor.setPosition(start);
        cursor.setPosition(start + rule.size(), QTextCursor::KeepAnchor);
        editor_->setTextCursor(cursor);
    }

private:
    void updatePresetButton()
    {
        bool any = false;
        for (QCheckBox *box : preset_boxes_)
            any = any || box->isChecked();
        add_button_->setEnabled(loaded_ && any);
    }

    void updatePreview()
    {
        if (path_edit_->text().trimmed().isEmpty()) {
            result_label_->clear();
            return;
        }
        const bool ignored = ignore_folder::isPathIgnored(worktree_, rulesText(), path_edit_->text());
        result_label_->setText(ignored ? tr("Ignored") : tr("Included"));
    }

    void onSave()
    {
        if (save()) {
            accept();
            return;
        }
        qWarning("failed to save exclusions for %s", qUtf8Printable(root_));
        QMessageBox::warning(this, windowTitle(), errorText());
    }

    QString worktree_;
    QString root_;
    ignore_folder::FileState state_;
    ignore_folder::DecodedRules decoded_;
    bool loaded_ = false;
    QList<QStringList> preset_folders_;
};

#endif // SEAFILE_CLIENT_MANAGE_EXCLUSIONS_DIALOG_H
