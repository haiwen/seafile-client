#include <QDesktopServices>
#include <QDir>
#include <QFileInfo>
#include <QMessageBox>
#include <QScopedPointer>
#include <QScopedValueRollback>
#include <QStringList>
#include <QUrl>
#include <QUrlQuery>

#include <cstdlib>

#include "utils/utils.h"
#include "account-mgr.h"
#include "seafile-applet.h"
#include "rpc/rpc-client.h"
#include "rpc/rpc-server.h"
#include "rpc/local-repo.h"

#include "account.h"
#include "open-local-helper.h"

namespace {

const char *kSeafileProtocolScheme = "seafile";
const char *kSeafileProtocolHostOpenFile = "openfile";
const int kMaxOpenLocalUrlLength = 16 * 1024;
const int kStartupCheckIntervalMs = 1000;

bool normalizeRepoPath(const QString &path, QString *normalized, QString *reason)
{
    for (const QChar ch : path) {
        if (ch == '\\' || ch == ':' || ch.category() == QChar::Other_Control) {
            *reason = QStringLiteral("The path contains a forbidden character.");
            return false;
        }
    }

    QStringList parts;
    const QStringList input_parts = path.split('/', Qt::SkipEmptyParts);
    for (const QString &part : input_parts) {
        if (part == "..") {
            *reason = QStringLiteral("The path contains a parent-folder component.");
            return false;
        } else if (part == ".") {
            continue;
        }
#if defined(Q_OS_WIN32)
        if (part.endsWith('.') || part.endsWith(' ')) {
            *reason = QStringLiteral("A path component ends with a dot or space.");
            return false;
        }
#endif
        parts.append(part);
    }
    *normalized = parts.join('/');
    return true;
}

bool parseOpenLocalUrl(const QUrl &url, QString *repo_id, QString *path, QString *reason)
{
    if (!url.isValid()) {
        *reason = QStringLiteral("The URL is invalid.");
    } else if (url.toEncoded().size() > kMaxOpenLocalUrlLength) {
        *reason = QStringLiteral("The URL exceeds 16 KiB.");
    } else if (url.scheme() != kSeafileProtocolScheme) {
        *reason = QStringLiteral("The URL scheme is not supported.");
    } else if (url.host() != kSeafileProtocolHostOpenFile) {
        *reason = QStringLiteral("The URL command is not supported.");
    } else {
        const QUrlQuery query(url);
        *repo_id = query.queryItemValue("repo_id", QUrl::FullyDecoded).toLower();
        const QString input_path = query.queryItemValue("path", QUrl::FullyDecoded);
        if (repo_id->isEmpty()) {
            *reason = QStringLiteral("The library ID is missing.");
        } else if (input_path.isEmpty()) {
            *reason = QStringLiteral("The path is missing.");
        } else {
            return normalizeRepoPath(input_path, path, reason);
        }
    }
    return false;
}

bool pathIsWithin(const QString &root, const QString &path)
{
    QString prefix = QDir::cleanPath(QDir::fromNativeSeparators(root));
    const QString target = QDir::cleanPath(QDir::fromNativeSeparators(path));
    if (target == prefix) {
        return true;
    }
    if (!prefix.endsWith('/')) {
        prefix += '/';
    }
    // Be conservative even on Windows, where individual folders can be case-sensitive.
    return target.startsWith(prefix, Qt::CaseSensitive);
}

bool validateLocalPath(const QString &worktree, const QString &repo_path,
                       QString *path_to_open, QString *reason, QString *message)
{
    const QString root = QDir::cleanPath(QDir::fromNativeSeparators(worktree));
    const QString target = QDir::cleanPath(QDir(root).filePath(repo_path));
    const QFileInfo root_info(root);
    const QFileInfo target_info(target);
    if (!pathIsWithin(root, target)) {
        *reason = QStringLiteral("The target path is outside the local library folder.");
        *message = OpenLocalHelper::tr("The file or folder is outside the local library folder.");
    } else if (!root_info.isDir()) {
        *reason = QStringLiteral("The local library folder is missing or is not a folder: \"%1\".").arg(root);
        *message = OpenLocalHelper::tr("The local library folder is unavailable. Check that it exists and is accessible.");
    } else if (!target_info.exists() || (!target_info.isFile() && !target_info.isDir())) {
        *reason = QStringLiteral("The target is unavailable or is not a regular file or folder: \"%1\".").arg(target);
        *message = OpenLocalHelper::tr("The local file or folder is unavailable. Check that it exists and is accessible.");
    } else {
        const QString actual_root = root_info.canonicalFilePath();
        const QString actual_target = target_info.canonicalFilePath();
        if (actual_root.isEmpty() || actual_target.isEmpty()) {
            *reason = QStringLiteral("Could not resolve the real paths of the library folder \"%1\" and target \"%2\".").arg(root, target);
            *message = OpenLocalHelper::tr("The local file or folder path could not be verified.");
        } else if (!pathIsWithin(actual_root, actual_target)) {
            *reason = QStringLiteral("The target \"%1\" resolves outside the library folder \"%2\": \"%3\".").arg(target, actual_root, actual_target);
            *message = OpenLocalHelper::tr("The file or folder is outside the local library folder.");
        } else {
            *path_to_open = actual_target;
            return true;
        }
    }
    return false;
}

} // namespace

OpenLocalHelper* OpenLocalHelper::singleton_ = NULL;

OpenLocalHelper::OpenLocalHelper()
{
    retry_timer_.setInterval(kStartupCheckIntervalMs);
    connect(&retry_timer_, &QTimer::timeout,
            this, &OpenLocalHelper::checkPendingOpenLocalRequest);
    QDesktopServices::setUrlHandler(kSeafileProtocolScheme, this, "openLocalFile");
}

OpenLocalHelper::~OpenLocalHelper()
{
    QDesktopServices::unsetUrlHandler(kSeafileProtocolScheme);
}

OpenLocalHelper*
OpenLocalHelper::instance()
{
    if (singleton_ == NULL) {
        static OpenLocalHelper instance;
        singleton_ = &instance;
    }

    return singleton_;
}

QUrl OpenLocalHelper::generateLocalFileSeafileUrl(const QString& repo_id, const Account& account, const QString& path)
{
    QUrl url;
    url.setScheme(kSeafileProtocolScheme);
    url.setHost(kSeafileProtocolHostOpenFile);

    QUrlQuery url_query;
    url_query.addQueryItem("repo_id",  repo_id);
    url_query.addQueryItem("path",  path);
    url.setQuery(url_query);

    return url;
}

QUrl OpenLocalHelper::generateLocalFileWebUrl(const QString& repo_id, const Account& account, const QString& path)
{
    QString fixed_path = path.startsWith("/") ? path : "/" + path;
    if (fixed_path.endsWith("/"))
        return account.getAbsoluteUrl("/#common/lib/" + repo_id + (fixed_path == "/" ?
                                      "/" : fixed_path.left(fixed_path.size() - 1)));
    else
        return account.getAbsoluteUrl("/lib/" + repo_id + "/file" + fixed_path);
}

bool OpenLocalHelper::openLocalFile(const QUrl &url)
{
    QString repo_id;
    QString path;
    QString reason;
    if (!parseOpenLocalUrl(url, &repo_id, &path, &reason)) {
        qWarning("[OpenLocal] Rejected the link: %s", toCStr(reason));
        if (seafApplet && seafApplet->started() && seafApplet->mainWindow()) {
            messageBox(tr("The link is invalid and cannot be opened."));
        }
        return false;
    }

    if (!pending_repo_id_.isEmpty()) {
        qInfo("[OpenLocal] Request #%llu: Replaced by a newer request after %lld ms.",
              static_cast<unsigned long long>(request_id_), pending_elapsed_.elapsed());
    }
    pending_repo_id_ = repo_id;
    pending_path_ = path;
    ++request_id_;
    pending_elapsed_.start();
    last_wait_reason_.clear();
    qInfo("[OpenLocal] Request #%llu: Accepted a link for library \"%s\", path \"%s\".",
          static_cast<unsigned long long>(request_id_), qUtf8Printable(repo_id), qUtf8Printable(path));
    QTimer::singleShot(0, this, &OpenLocalHelper::checkPendingOpenLocalRequest);
    return true;
}

void OpenLocalHelper::messageBox(const QString& msg)
{
    seafApplet->messageBox(msg);
}

void OpenLocalHelper::clearPendingRequest()
{
    pending_repo_id_.clear();
    pending_path_.clear();
    last_wait_reason_.clear();
    retry_timer_.stop();
}

void OpenLocalHelper::failRequest(const QString &reason, const QString &message)
{
    qWarning("[OpenLocal] Request #%llu: Failed for library \"%s\", path \"%s\" after %lld ms. %s",
             static_cast<unsigned long long>(request_id_), qUtf8Printable(pending_repo_id_),
             qUtf8Printable(pending_path_), pending_elapsed_.elapsed(), qUtf8Printable(reason));
    clearPendingRequest();
    messageBox(message);
}

void OpenLocalHelper::handleOpenLocalFromCommandLine(const QString &url)
{
    bool connected = false;
    bool sent = false;
    {
        QScopedPointer<SeafileAppletRpcServer::Client> client(SeafileAppletRpcServer::getClient());
        connected = client->connect();
        if (connected) {
            sent = client->sendOpenSeafileUrlCommand(QUrl(url));
        }
    }

    if (connected && sent) {
        exit(EXIT_SUCCESS);
    } else if (connected) {
        qWarning("[OpenLocal] Could not send the link to the running client.");
        QMessageBox::warning(nullptr, getBrand(),
                             tr("Could not send the link to the running client. Please try again."));
        exit(EXIT_FAILURE);
    } else {
        // No RPC connection is available. Accept the link locally, then let
        // main() enforce the single-instance check before starting the applet.
        openLocalFile(QUrl(url));
    }
}

void OpenLocalHelper::checkPendingOpenLocalRequest()
{
    if (processing_) {
        return;
    }
    QScopedValueRollback<bool> processing(processing_, true);
    if (pending_repo_id_.isEmpty()) {
        retry_timer_.stop();
        return;
    }
    if (seafApplet && seafApplet->closingDown()) {
        retry_timer_.stop();
        return;
    }

    QString wait_reason;
    if (!seafApplet || !seafApplet->started() || !seafApplet->mainWindow()) {
        wait_reason = QStringLiteral("Waiting for the client to finish starting.");
    } else if (!seafApplet->rpcClient() || !seafApplet->rpcClient()->isConnected()) {
        wait_reason = QStringLiteral("Waiting for the local service connection.");
    }
    if (!wait_reason.isEmpty()) {
        if (wait_reason != last_wait_reason_) {
            qInfo("[OpenLocal] Request #%llu: %s",
                  static_cast<unsigned long long>(request_id_), toCStr(wait_reason));
            last_wait_reason_ = wait_reason;
        }
        if (!retry_timer_.isActive()) {
            retry_timer_.start();
        }
        return;
    }
    retry_timer_.stop();

    const QString repo_id = pending_repo_id_;
    const QString repo_path = pending_path_;
    qInfo("[OpenLocal] Request #%llu: Processing library \"%s\", path \"%s\".",
          static_cast<unsigned long long>(request_id_), qUtf8Printable(repo_id), qUtf8Printable(repo_path));

    bool has_login = false;
    for (const Account &account : seafApplet->accountManager()->accounts()) {
        if (account.isValid()) {
            has_login = true;
            break;
        }
    }
    if (!has_login) {
        failRequest(QStringLiteral("No account is logged in."),
                    tr("Please log in before opening a local file or folder."));
        return;
    }

    LocalRepo repo;
    const int result = seafApplet->rpcClient()->getLocalRepo(repo_id, &repo);
    if (result < 0 || !repo.isValid()) {
        failRequest(QStringLiteral("Could not query a valid local library from the local service."),
                    tr("The local library is unavailable. Make sure it is synced to this client and try again."));
        return;
    }

    const Account mapped_account = seafApplet->accountManager()->getAccountByRepo(repo_id);
    // A default Account has no identity. A logged-out account retains its identity.
    if ((!mapped_account.serverUrl.isEmpty() || !mapped_account.username.isEmpty()) &&
        !mapped_account.isValid()) {
        failRequest(QStringLiteral("The account associated with the local library is logged out."),
                    tr("Please log in to the account associated with this local library."));
        return;
    }
    QString path_to_open;
    QString reason;
    QString message;
    if (repo.worktree.isEmpty()) {
        reason = QStringLiteral("The local library has no worktree path.");
    } else if (!QDir::isAbsolutePath(repo.worktree)) {
        reason = QStringLiteral("The local library worktree path is not absolute: \"%1\".").arg(repo.worktree);
    } else if (repo.worktree_invalid) {
        reason = QStringLiteral("The local service marked the library worktree invalid: \"%1\".").arg(repo.worktree);
    }
    if (!reason.isEmpty()) {
        failRequest(reason,
                    tr("The local library folder is unavailable. Check that it exists and is accessible."));
        return;
    }
    if (!validateLocalPath(repo.worktree, repo_path, &path_to_open, &reason, &message)) {
        failRequest(reason, message);
        return;
    }
#if defined(Q_OS_WIN32)
    const bool had_scale_factors = qEnvironmentVariableIsSet("QT_SCREEN_SCALE_FACTORS");
    const QByteArray scale_factors = qgetenv("QT_SCREEN_SCALE_FACTORS");
    qputenv("QT_SCREEN_SCALE_FACTORS", "1");
#endif
    const bool opened = openUrl(QUrl::fromLocalFile(path_to_open));
#if defined(Q_OS_WIN32)
    if (had_scale_factors) {
        qputenv("QT_SCREEN_SCALE_FACTORS", scale_factors);
    } else {
        qunsetenv("QT_SCREEN_SCALE_FACTORS");
    }
#endif
    if (!opened) {
        failRequest(QStringLiteral("The system rejected the open request for \"%1\".").arg(path_to_open),
                    tr("The system could not open the file or folder."));
        return;
    }
    qInfo("[OpenLocal] Request #%llu: Submitted \"%s\" to the system after %lld ms.",
          static_cast<unsigned long long>(request_id_), toCStr(path_to_open), pending_elapsed_.elapsed());
    clearPendingRequest();
}

bool OpenLocalHelper::activateRunningInstance()
{
    QScopedPointer<SeafileAppletRpcServer::Client> client(SeafileAppletRpcServer::getClient());
    return client->connect() && client->sendActivateCommand();
}
