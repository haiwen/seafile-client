#ifndef SEAFILE_CLIENT_OPEN_LOCAL_FILE_HELPER_H
#define SEAFILE_CLIENT_OPEN_LOCAL_FILE_HELPER_H

#include <QObject>
#include <QElapsedTimer>
#include <QTimer>
#include <QUrl>
#include <QString>
class Account;

/**
 * Helper class to handle open local file request
 */
class OpenLocalHelper : public QObject
{
    Q_OBJECT
public:
    static OpenLocalHelper* instance();

    QUrl generateLocalFileSeafileUrl(const QString& repo_id, const Account& account, const QString& path);
    QUrl generateLocalFileWebUrl(const QString& repo_id, const Account& account, const QString& path);

    void handleOpenLocalFromCommandLine(const QString &url);

    bool activateRunningInstance();

public slots:
    // True means the link was accepted, not that the system opened its target.
    bool openLocalFile(const QUrl &url);

private slots:
    void checkPendingOpenLocalRequest();

private:
    static OpenLocalHelper* singleton_;

    OpenLocalHelper();
    ~OpenLocalHelper();

    void messageBox(const QString& msg);
    void clearPendingRequest();
    void failRequest(const QString &reason, const QString &message);

    QString pending_repo_id_;
    QString pending_path_;
    quint64 request_id_ = 0;
    QElapsedTimer pending_elapsed_;
    QTimer retry_timer_;
    QString last_wait_reason_;
    bool processing_ = false;
};


#endif // SEAFILE_CLIENT_OPEN_LOCAL_FILE_HELPER_H
