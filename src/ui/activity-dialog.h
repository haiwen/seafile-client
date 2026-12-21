#ifndef SEAFILE_CLIENT_ACTIVITY_DIALOG_H
#define SEAFILE_CLIENT_ACTIVITY_DIALOG_H

// Header-only "Activity and diagnostics" window. No Q_OBJECT, so it needs no
// moc or CMake entry: lambdas for connections, Q_DECLARE_TR_FUNCTIONS for tr().

#include <functional>
#include <vector>

#include <QtWidgets>

#include "activity-diagnostics.h"
#include "message-poller.h"
#include "rpc/local-repo.h"
#include "rpc/rpc-client.h"
#include "rpc/sync-error.h"
#include "seafile-applet.h"
#include "utils/utils.h"

class ActivityDialog : public QDialog {
    Q_DECLARE_TR_FUNCTIONS(ActivityDialog)

public:
    enum { kColName, kColStatus, kColLastSync, kColCount };
    static const int kRefreshMsec = 2000;
    static const int kMaxRecentErrors = 10;

    explicit ActivityDialog(std::function<void()> show_sync_errors, QWidget *parent = nullptr)
        : QDialog(parent), show_sync_errors_(show_sync_errors)
    {
        setWindowTitle(tr("Activity and diagnostics"));
        setWindowIcon(QIcon(":/images/seafile.png"));
        setWindowFlags(windowFlags() & ~Qt::WindowContextHelpButtonHint);
        setSizeGripEnabled(true);

        filter_ = new QLineEdit;
        filter_->setPlaceholderText(tr("Filter libraries"));
        filter_->setClearButtonEnabled(true);
        filter_->setAccessibleName(tr("Filter libraries"));

        table_ = new QTableWidget(0, kColCount);
        table_->setHorizontalHeaderLabels({tr("Library"), tr("Status"), tr("Last sync")});
        table_->setSelectionBehavior(QAbstractItemView::SelectRows);
        table_->setSelectionMode(QAbstractItemView::SingleSelection);
        table_->setEditTriggers(QAbstractItemView::NoEditTriggers);
        table_->verticalHeader()->hide();
        table_->horizontalHeader()->setSectionResizeMode(kColName, QHeaderView::Stretch);
        table_->horizontalHeader()->setSectionResizeMode(kColStatus, QHeaderView::ResizeToContents);
        table_->horizontalHeader()->setSectionResizeMode(kColLastSync, QHeaderView::ResizeToContents);

        rates_ = new QLabel;
        errors_ = new QLabel;
        errors_->setTextFormat(Qt::RichText);
        errors_->setWordWrap(true);
        errors_->setTextInteractionFlags(Qt::LinksAccessibleByMouse | Qt::LinksAccessibleByKeyboard);

        show_btn_ = new QPushButton(
#if defined(Q_OS_MACOS)
            tr("Show in Finder")
#else
            tr("Show in folder")
#endif
        );
        QPushButton *copy_btn = new QPushButton(tr("Copy diagnostics"));
        QPushButton *close_btn = new QPushButton(tr("Close"));

        QHBoxLayout *buttons = new QHBoxLayout;
        buttons->addWidget(show_btn_);
        buttons->addWidget(copy_btn);
        auto *review = new QPushButton(tr("Review held uploads"));
        buttons->addWidget(review);
        connect(review, &QPushButton::clicked, this, [] {
            seafApplet->messagePoller()->reviewHeldUploads();
        });
        buttons->addStretch();
        buttons->addWidget(close_btn);

        QVBoxLayout *layout = new QVBoxLayout(this);
        layout->addWidget(filter_);
        layout->addWidget(table_, 1);
        layout->addWidget(rates_);
        layout->addWidget(errors_);
        layout->addLayout(buttons);
        resize(640, 420);

        timer_ = new QTimer(this);
        timer_->setInterval(kRefreshMsec);
        connect(timer_, &QTimer::timeout, this, [this] { refresh(); });
        connect(filter_, &QLineEdit::textChanged, this, [this] { applyFilter(); });
        connect(table_, &QTableWidget::itemSelectionChanged, this, [this] { updateButtons(); });
        connect(errors_, &QLabel::linkActivated, this, [this] { if (show_sync_errors_) show_sync_errors_(); });
        connect(show_btn_, &QPushButton::clicked, this, [this] {
            const QString path = selectedWorktree();
            if (!path.isEmpty())
                showInGraphicalShell(path);
        });
        connect(copy_btn, &QPushButton::clicked, this, [this] {
            QApplication::clipboard()->setText(activity::diagnosticsText(
                activity::countRows(rows_), STRINGIZE(SEAFILE_CLIENT_VERSION),
                up_rate_, down_rate_, recent_errors_));
        });
        connect(close_btn, &QPushButton::clicked, this, &QDialog::close);
        updateButtons();
    }

protected:
    void showEvent(QShowEvent *event) override
    {
        QDialog::showEvent(event);
        refresh();
        timer_->start();
    }

    void hideEvent(QHideEvent *event) override
    {
        timer_->stop();
        QDialog::hideEvent(event);
    }

private:
    static activity::State toState(const LocalRepo& repo)
    {
        if (repo.worktree_invalid)
            return activity::State::Error;
        switch (repo.sync_state) {
        case LocalRepo::SYNC_STATE_DONE: return activity::State::Synced;
        case LocalRepo::SYNC_STATE_INIT:
        case LocalRepo::SYNC_STATE_ING: return activity::State::Syncing;
        case LocalRepo::SYNC_STATE_WAITING: return activity::State::Waiting;
        case LocalRepo::SYNC_STATE_ERROR: return activity::State::Error;
        case LocalRepo::SYNC_STATE_DISABLED: return activity::State::Disabled;
        default: return activity::State::Unknown;
        }
    }

    void refresh()
    {
        SeafileRpcClient *rpc = seafApplet->rpcClient();
        std::vector<LocalRepo> libraries;
        if (!rpc || !rpc->isConnected() || rpc->listLocalRepos(&libraries) < 0) {
            rows_.clear();
            populate();
            errors_->clear();
            recent_errors_ = up_rate_ = down_rate_ = 0;
            rates_->setText(tr("Not connected to the sync daemon"));
            return;
        }

        QVector<activity::LibraryRow> rows;
        for (LocalRepo& repo : libraries) {
            rpc->getSyncStatus(repo);
            activity::LibraryRow row;
            row.id = repo.id;
            row.name = repo.name;
            row.worktree = repo.worktree_invalid ? QString() : repo.worktree;
            row.last_sync = repo.last_sync_time;
            row.state = toState(repo);
            row.status = repo.worktree_invalid ? tr("Folder not found")
                : (repo.sync_state == LocalRepo::SYNC_STATE_ERROR && !repo.sync_error_str.isEmpty())
                    ? repo.sync_error_str : repo.sync_state_str;
            rows.append(row);
        }
        const QString selected = selectedId();
        rows_ = rows;

        int up = 0, down = 0;
        up_rate_ = rpc->getUploadRate(&up) < 0 ? 0 : up;
        down_rate_ = rpc->getDownloadRate(&down) < 0 ? 0 : down;
        rates_->setText(tr("Upload: %1/s    Download: %2/s")
                        .arg(readableFileSize(up_rate_), readableFileSize(down_rate_)));

        std::vector<SyncError> errors;
        recent_errors_ = rpc->getSyncErrors(&errors, 0, kMaxRecentErrors) ? int(errors.size()) : 0;
        const QString link = QString("<a href=\"#\">%1</a>").arg(tr("Sync errors").toHtmlEscaped());
        if (recent_errors_ == 0) {
            errors_->setText(tr("No recent sync errors.") + " " + link);
        } else {
            QStringList lines;
            for (const SyncError& e : errors)
                lines << QString("%1: %2").arg(e.repo_name.toHtmlEscaped(), e.error_str.toHtmlEscaped());
            errors_->setText(tr("Recent sync errors:") + "<br>" + lines.join("<br>") + "<br>" + link);
        }

        populate(selected);
    }

    void populate(const QString& selected = QString())
    {
        table_->clearSelection();
        table_->setRowCount(rows_.size());
        for (int i = 0; i < rows_.size(); ++i) {
            const activity::LibraryRow& r = rows_[i];
            const QString last = r.last_sync > 0 ? translateCommitTime(r.last_sync) : tr("Never");
            setCell(i, kColName, r.name);
            setCell(i, kColStatus, r.status);
            setCell(i, kColLastSync, last);
            table_->item(i, kColName)->setData(Qt::UserRole, r.id);
            if (!selected.isEmpty() && r.id == selected)
                table_->selectRow(i);
        }
        applyFilter();
    }

    void setCell(int row, int col, const QString& text)
    {
        QTableWidgetItem *item = table_->item(row, col);
        if (!item)
            table_->setItem(row, col, new QTableWidgetItem(text));
        else if (item->text() != text)
            item->setText(text);
    }

    void applyFilter()
    {
        for (int i = 0; i < rows_.size(); ++i)
            table_->setRowHidden(i, !activity::matchesFilter(rows_[i], filter_->text()));
        updateButtons();
    }

    int selectedRow() const
    {
        const QList<QTableWidgetItem *> items = table_->selectedItems();
        if (items.isEmpty())
            return -1;
        const int row = items.first()->row();
        return row < rows_.size() && !table_->isRowHidden(row) ? row : -1;
    }

    QString selectedId() const
    {
        const int row = selectedRow();
        return row < 0 ? QString() : rows_[row].id;
    }

    QString selectedWorktree() const
    {
        const int row = selectedRow();
        return row < 0 ? QString() : rows_[row].worktree;
    }

    void updateButtons() { show_btn_->setEnabled(!selectedWorktree().isEmpty()); }

    std::function<void()> show_sync_errors_;
    QLineEdit *filter_;
    QTableWidget *table_;
    QLabel *rates_;
    QLabel *errors_;
    QPushButton *show_btn_;
    QTimer *timer_;
    QVector<activity::LibraryRow> rows_;
    qint64 up_rate_ = 0;
    qint64 down_rate_ = 0;
    int recent_errors_ = 0;
};

#endif // SEAFILE_CLIENT_ACTIVITY_DIALOG_H
