#include <QPainter>
#include <QApplication>
#include <QPixmap>
#include <QToolTip>
#include <QSortFilterProxyModel>

#include "utils/utils.h"
#include "utils/paint-utils.h"
#include "seafile-applet.h"
#include "settings-mgr.h"
#include "api/server-repo.h"
#include "repo-item.h"
#include "repo-tree-view.h"
#include "repo-tree-model.h"
#include "rpc/rpc-client.h"
#include "rpc/local-repo.h"
#include "account-mgr.h"
#include "repo-service.h"
#include "QtAwesome.h"
#include "sync-error-service.h"
#include "utils/seafile-error.h"

#include "repo-item-delegate.h"

namespace {

/**
            RepoName
   RepoIcon          statusIcon
            subtitle
 */

const int kMarginLeft = 16;
const int kPadding = 2;
const int kRepoRowHeight = 40;
const int kRepoIconSize = 20;
const int kRepoIconColumn = 24;
const int kStatusIconSize = 16;
const int kStatusRightInset = 26;
const int kLineGap = 1;
const int kRepoNameWidth = 175;

const int kRepoCategoryVerticalMargin = 10;
const int kRepoCategoryNameMaxWidth = 400;
const int kRepoCategoryIndicatorWidth = 20;
const int kRepoCategoryIndicatorHeight = 20;
const int kMarginBetweenIndicatorAndName = 5;
const int kMarginBetweenRepoIconAndName = 10;
const int kMarginBetweenRepoNameAndStatus = 8;

const int kRepoNameFontSize = 14;
const int kSubtitleFontSize = 10;
const int kRepoCategoryNameFontSize = 14;
const int kRepoCategoryCountFontSizeAlpha = 14;
const int kRepoCategoryCountMarginRightAlpha = 20;

} // namespace

RepoItemDelegate::RepoItemDelegate(QObject *parent)
  : QStyledItemDelegate(parent)
{
}

QSize RepoItemDelegate::sizeHint(const QStyleOptionViewItem &option,
                                 const QModelIndex &index) const
{
    QStandardItem *item = getItem(index);
    if (!item) {
        return QStyledItemDelegate::sizeHint(option, index);
    }

    if (item->type() == REPO_ITEM_TYPE) {
        return sizeHintForRepoItem(option, (const RepoItem *)item);
    } else {
        // return QStyledItemDelegate::sizeHint(option, index);
        return sizeHintForRepoCategoryItem(option, (const RepoCategoryItem *)item);
    }
}

QSize RepoItemDelegate::sizeHintForRepoItem(const QStyleOptionViewItem &option,
                                            const RepoItem *item) const
{

    const int width = kMarginLeft + kPadding + kRepoIconColumn + kMarginBetweenRepoIconAndName
        + kRepoNameWidth + kMarginBetweenRepoNameAndStatus + kStatusIconSize + kStatusRightInset;
    const int textHeight = QFontMetrics(changeFontSize(option.font, kRepoNameFontSize)).height()
        + kLineGap + QFontMetrics(changeFontSize(option.font, kSubtitleFontSize)).height();
    return QSize(width, qMax(kRepoRowHeight, textHeight + 2 * kPadding));
}

QSize RepoItemDelegate::sizeHintForRepoCategoryItem(const QStyleOptionViewItem &option,
                                                    const RepoCategoryItem *item) const
{
    int width, height;

    QFontMetrics qfm(changeFontSize(option.font, kRepoCategoryNameFontSize));
    QSize size = qfm.size(0, item->name());

    width = qMin(size.width(), kRepoCategoryIndicatorWidth)
        + kMarginBetweenIndicatorAndName + kRepoCategoryNameMaxWidth;

    // height = qMax(size.height(), kRepoCategoryIndicatorHeight) + kPadding;
    height = qMax(size.height(), kRepoCategoryIndicatorHeight) + kRepoCategoryVerticalMargin * 2;

    RepoTreeModel *model = (RepoTreeModel *)item->model();
    model->repo_category_height = height;

    // qDebug("width = %d, height = %d\n", width, height);

    return QSize(width, height);
}


void RepoItemDelegate::paint(QPainter *painter,
                             const QStyleOptionViewItem& option,
                             const QModelIndex& index) const
{
    QStandardItem *item = getItem(index);
    if (!item) {
        QStyledItemDelegate::paint(painter, option, index);
        return;
    }

    if (item->type() == REPO_ITEM_TYPE) {
        paintRepoItem(painter, option, (RepoItem *)item);
    } else {
        paintRepoCategoryItem(painter, option, (RepoCategoryItem *)item);
    }

    // fix for showing first category if hidden
    RepoTreeView *view = static_cast<RepoTreeView*>(parent());
    QModelIndex top_index = view->indexAt(QPoint(0, 0)).parent();
    if (top_index.isValid()) {
        if (option.rect.contains(QPoint(0, 0))) {
            const RepoCategoryItem *category_item =
                static_cast<RepoCategoryItem *>(getItem(top_index));
            QStyleOptionViewItem category_option = option;
            category_option.rect = QRect(0, 0, option.rect.width(),
                                         sizeHintForRepoCategoryItem(option, category_item).height());
            paintRepoCategoryItem(painter, category_option, category_item);
        }
    }
}

void RepoItemDelegate::paintRepoItem(QPainter *painter,
                                     const QStyleOptionViewItem& option,
                                     const RepoItem *item) const
{
    const ServerRepo& repo = item->repo();
    RepoTreeModel *model = static_cast<RepoTreeModel *>(item->model());
    RepoTreeView *view = model->treeView();
    const auto *proxy = static_cast<QSortFilterProxyModel *>(view->model());
    const QModelIndex index = proxy->mapFromSource(model->indexFromItem(item));
    const bool highlighted = (option.state & (QStyle::State_HasFocus | QStyle::State_Selected))
        || view->getCurrentDropTarget() == index;
    painter->fillRect(option.rect, highlighted ? option.palette.highlight() : option.palette.base());

    int indent_left = 0;
    if (item->level() > 0) {
        indent_left = kRepoCategoryIndicatorWidth + kMarginBetweenIndicatorAndName;
    }

    const int iconLeft = option.rect.x() + kMarginLeft + kPadding + indent_left;
    const QRect repo_icon_rect(iconLeft + (kRepoIconColumn - kRepoIconSize) / 2,
                               option.rect.y() + (option.rect.height() - kRepoIconSize) / 2,
                               kRepoIconSize, kRepoIconSize);
    repo.getIcon().paint(painter, repo_icon_rect);

    const QRect status_icon_rect(option.rect.right() + 1 - kStatusRightInset - kStatusIconSize,
                                 option.rect.y() + (option.rect.height() - kStatusIconSize) / 2,
                                 kStatusIconSize, kStatusIconSize);
    const QFont nameFont = changeFontSize(option.font, kRepoNameFontSize);
    const QFont subtitleFont = changeFontSize(option.font, kSubtitleFontSize);
    const QFontMetrics nameMetrics(nameFont);
    const QFontMetrics subtitleMetrics(subtitleFont);
    const int textLeft = iconLeft + kRepoIconColumn + kMarginBetweenRepoIconAndName;
    const int textWidth = qMax(0, status_icon_rect.left() - kMarginBetweenRepoNameAndStatus - textLeft);
    const int textHeight = nameMetrics.height() + kLineGap + subtitleMetrics.height();
    const int textTop = option.rect.y() + (option.rect.height() - textHeight) / 2;
    QRect repo_name_rect(textLeft, textTop, textWidth, nameMetrics.height());
    QRect repo_desc_rect(textLeft, textTop + nameMetrics.height() + kLineGap,
                         textWidth, subtitleMetrics.height());

    painter->save();
    painter->setFont(nameFont);
    painter->setPen(option.palette.color(highlighted ? QPalette::HighlightedText : QPalette::Text));
    painter->drawText(repo_name_rect, Qt::AlignLeft | Qt::TextSingleLine,
                      nameMetrics.elidedText(repo.name, Qt::ElideRight, textWidth), &repo_name_rect);
    painter->restore();

    // Paint repo description
    QString description;
    const LocalRepo& r = item->localRepo();
    int repo_err_id = LastSyncError::instance()->getRepoSyncError(r.id);
    if (r.isValid()) {
        if (r.sync_state == LocalRepo::SYNC_STATE_ING) {
            description = r.sync_state_str;
            if (r.has_data_transfer) {
                int rate, percent;
                if (seafApplet->rpcClient()->getRepoTransferInfo(r.id, &rate, &percent) == 0) {
                    description += ", " + QString::number(percent) + "%";
                }
            }
        } else if (r.sync_state == LocalRepo::SYNC_STATE_ERROR) {
            description = r.getErrorString();
        } else if (r.sync_state == LocalRepo::SYNC_STATE_DONE && repo_err_id >= 0) {
            description = translateFileSyncErrorCode(repo_err_id);
        }
    } else {
        const CloneTask& task = item->cloneTask();
        if (task.isValid() && task.isDisplayable()) {
            if (task.error_str.length() > 0) {
                description = task.error_str;
            } else {
                description = task.state_str;
            }
        }
    }

    if (description.isEmpty()) {
        description = translateCommitTime(repo.mtime);
    }
    if (repo.isSubfolder()) {
        const ServerRepo parentRepo = RepoService::instance()->getRepo(repo.parent_repo_id);
        description += tr(", %1%2").arg(parentRepo.name).arg(repo.parent_path);
    }
    if (static_cast<RepoCategoryItem *>(item->parent())->categoryIndex() ==
        RepoTreeModel::CAT_INDEX_SHARED_REPOS) {
        description += QString(", %1").arg(repo.owner_name);
    }

    painter->save();
    painter->setFont(subtitleFont);
    painter->setPen(option.palette.color(highlighted ? QPalette::HighlightedText : QPalette::PlaceholderText));
    painter->drawText(repo_desc_rect, Qt::AlignLeft | Qt::TextSingleLine,
                      subtitleMetrics.elidedText(description, Qt::ElideRight, textWidth), &repo_desc_rect);
    painter->restore();

    getSyncStatusIcon(item, repo_err_id).paint(painter, status_icon_rect);

    // Update the metrics of this item
    RepoItem::Metrics metrics;
    QPoint shift(-option.rect.topLeft().x(), -option.rect.topLeft().y());
    metrics.icon_rect = repo_icon_rect;
    metrics.name_rect = repo_name_rect;
    metrics.subtitle_rect = repo_desc_rect;
    metrics.status_icon_rect = status_icon_rect;

    metrics.icon_rect.translate(shift);
    metrics.name_rect.translate(shift);
    metrics.subtitle_rect.translate(shift);
    metrics.status_icon_rect.translate(shift);

    item->setMetrics(metrics);
}

void RepoItemDelegate::paintRepoCategoryItem(QPainter *painter,
                                             const QStyleOptionViewItem& option,
                                             const RepoCategoryItem *item) const
{
    QBrush backBrush = option.palette.base();

    painter->save();
    painter->fillRect(option.rect, backBrush);
    painter->restore();

    // Paint the expand/collapse indicator
    painter->save();

    RepoTreeModel *model = (RepoTreeModel *)item->model();
    RepoTreeView *view = model->treeView();
    QModelIndex index = ((QSortFilterProxyModel *)view->model())->mapFromSource(model->indexFromItem(item));
    bool expanded = view->isExpanded(index);
    int indent_left = 0;
    if (item->level() > 0) {
        indent_left = kRepoCategoryIndicatorWidth + kMarginBetweenIndicatorAndName;
    }

    int repo_category_text_height = ::textHeightInFont(item->name(), changeFontSize(option.font, kRepoCategoryNameFontSize));
    int vertical_padding_between_indicator_and_name = (repo_category_text_height - kRepoCategoryIndicatorHeight) / 2;

    int indicator_offset = (kRepoIconColumn - kRepoCategoryIndicatorWidth) / 2;
    QRect indicator_rect(option.rect.topLeft() +
                         QPoint(kPadding + indicator_offset + kMarginLeft + indent_left,
                                kRepoCategoryVerticalMargin + vertical_padding_between_indicator_and_name),
                         QSize(kRepoCategoryIndicatorWidth, kRepoCategoryIndicatorHeight));
    const QIcon icon = awesome->icon(expanded ? icon_caret_down : icon_caret_right,
                                     option.palette.color(QPalette::PlaceholderText));
    icon.paint(painter, indicator_rect);
    painter->restore();

    // Paint category name

    // calculate the count of synced repos
    int synced_repos = 0;
    for (int i = 0; i < item->rowCount(); ++i) {
        QStandardItem *child = item->child(i);
        if (child->type() == REPO_ITEM_TYPE) {
            RepoItem *repo_item = static_cast<RepoItem *>(child);
            if (repo_item->localRepo().isValid())
                ++synced_repos;
        } else {
            RepoCategoryItem *cat_item = static_cast<RepoCategoryItem *>(child);
            for (int j = 0; j < cat_item->rowCount(); ++j) {
                RepoItem *repo_item = static_cast<RepoItem *>(cat_item->child(j));
                if (repo_item->localRepo().isValid())
                    ++synced_repos;
            }
        }
    }
    const QString category_count_text = QString::number(synced_repos) + "/" + QString::number(item->matchedReposCount());
    const int category_count_width = ::textWidthInFont(category_count_text, changeFontSize(option.font, kRepoCategoryCountFontSizeAlpha));

    painter->save();

    int right_shift = kRepoIconColumn + kMarginBetweenRepoIconAndName - kRepoCategoryIndicatorWidth;
    QPoint category_name_pos = indicator_rect.topRight() +
                               QPoint(right_shift - 1, - vertical_padding_between_indicator_and_name);
    QRect category_name_rect(category_name_pos,
                             option.rect.bottomRight() - QPoint(kPadding + category_count_width + kRepoCategoryCountMarginRightAlpha,
                                                                kRepoCategoryVerticalMargin));
    painter->setPen(option.palette.text().color());
    painter->setFont(changeFontSize(option.font, kRepoCategoryNameFontSize));
    painter->drawText(category_name_rect,
                      Qt::AlignLeft | Qt::AlignTop | Qt::TextWordWrap,
                      fitTextToWidth(item->name(), painter->font(), category_name_rect.width()));
    painter->restore();

    // Paint category count
    painter->save();
    QPoint category_count_pos = option.rect.topRight() +
                                QPoint(-category_count_width - kRepoCategoryCountMarginRightAlpha, 0);
    category_count_pos.setY(category_name_pos.y());
    QRect category_count_rect(category_count_pos,
                              option.rect.bottomRight() - QPoint(kRepoCategoryCountMarginRightAlpha, kRepoCategoryVerticalMargin));
    painter->setFont(changeFontSize(option.font, kRepoCategoryCountFontSizeAlpha));
    painter->setPen(option.palette.color(QPalette::PlaceholderText));
    painter->drawText(category_count_rect,
                      Qt::AlignLeft | Qt::AlignTop,
                      category_count_text);
    painter->restore();
}

QIcon RepoItemDelegate::getSyncStatusIcon(const RepoItem *item, int err_id) const
{
    const QString prefix = ":/images/sync/";
    const LocalRepo& repo = item->localRepo();
    QString icon;
    if (!repo.isValid()) {
        icon = "cloud-unsynced";
    } else if (!seafApplet->settingsManager()->autoSync()) {
        icon = "pause";
    } else if (repo.sync_state == LocalRepo::SYNC_STATE_DONE && err_id >= 0) {
        icon = "exclamation";
    } else {
        switch (repo.sync_state) {
        case LocalRepo::SYNC_STATE_DONE:
            icon = "cloud-synced";
            break;
        case LocalRepo::SYNC_STATE_ING:
            icon = "cloud-sync";
            break;
        case LocalRepo::SYNC_STATE_ERROR:
            icon = "exclamation";
            break;
        case LocalRepo::SYNC_STATE_WAITING:
            icon = "waiting";
            break;
        case LocalRepo::SYNC_STATE_DISABLED:
            icon = "pause";
            break;
        case LocalRepo::SYNC_STATE_UNKNOWN:
            icon = "question";
            break;
        case LocalRepo::SYNC_STATE_INIT:
            // If the repo is in "sync init", we just display the previous
            // icon.
            icon = last_icon_map_.value(repo.id, "waiting");
            break;
        }
    }

    last_icon_map_[repo.id] = icon;

    return QIcon(prefix + icon + ".png");
}

QStandardItem* RepoItemDelegate::getItem(const QModelIndex &index) const
{
    if (!index.isValid()) {
        return NULL;
    }
    QSortFilterProxyModel *proxy = (QSortFilterProxyModel *)index.model();
    RepoTreeModel *tree_model_ = (RepoTreeModel *)(proxy->sourceModel());
    QStandardItem *item = tree_model_->itemFromIndex(proxy->mapToSource(index));
    if (item->type() != REPO_ITEM_TYPE &&
        item->type() != REPO_CATEGORY_TYPE) {
        return NULL;
    }
    return item;
}

void RepoItemDelegate::showRepoItemToolTip(const RepoItem *item,
                                           const QPoint& global_pos,
                                           QWidget *viewport,
                                           const QRect& rect) const
{
    const LocalRepo& local_repo = item->localRepo();
    int repo_err_id = LastSyncError::instance()->getRepoSyncError(local_repo.id);

    QString text;
    if (local_repo.isValid()) {
        if (local_repo.sync_state == LocalRepo::SYNC_STATE_ERROR) {
            text = local_repo.getErrorString();
        } else if (local_repo.sync_state == LocalRepo::SYNC_STATE_DONE && repo_err_id >= 0) {
            text = translateFileSyncErrorCode(repo_err_id);
        } else {
            text = local_repo.sync_state_str;
        }
    } else {
        const CloneTask& task = item->cloneTask();
        if (task.isValid() && task.isDisplayable()) {
            if (task.error_str.length() > 0) {
                text = task.error_str;
            } else {
                text = task.state_str;
            }
        }
    }

    QToolTip::showText(global_pos, text, viewport, rect);
}
