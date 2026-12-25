#ifndef SEAFILE_CLIENT_UTILS_H_
#define SEAFILE_CLIENT_UTILS_H_

#include <jansson.h>
#include <QString>
#include <QDir>
#include <QMap>
#include <QHash>
#include <QUrl>
#include <QSslError>

class QSslCipher;
class QSslCertificate;

#define toCStr(_s)   ((_s).isNull() ? NULL : (_s).toUtf8().data())

#if defined(Q_OS_MACOS)
#include <QCoreApplication>
#include <QDir>
// CMake builds can be packaged after compilation, outside the Xcode generator.
inline QString seafileResourcePath(const QString& name)
{
    const QDir bin(QCoreApplication::applicationDirPath());
    if (bin.absolutePath().endsWith("/Contents/MacOS"))
        return QDir::cleanPath(bin.filePath("../Resources/" + name));
    return name;
}
#define RESOURCE_PATH(_name) seafileResourcePath(_name)
#else
#define RESOURCE_PATH(_name)  (_name)
#endif

struct sqlite3;
struct sqlite3_stmt;

typedef bool (*SqliteRowFunc) (sqlite3_stmt *stmt, void *data);

sqlite3_stmt *sqlite_query_prepare (sqlite3 *db, const char *sql);

int sqlite_query_exec (sqlite3 *db, const char *sql);

int sqlite_foreach_selected_row (sqlite3 *db, const char *sql,
                                 SqliteRowFunc callback, void *data);

int checkdir_with_mkdir (const char *dir);

int get_seafile_auto_start();

int set_seafile_auto_start(bool on);

int set_seafile_dock_icon_style(bool hidden);

typedef bool (*KeyValueFunc) (void *data, const char *key,
                              const char *value);

bool parse_key_value_pairs (char *string, KeyValueFunc func, void *data);

QString getBrand();

QString translateCommitTime(qint64 timestamp, bool hours_and_minutes = false);

QString readableFileSize(qint64 size);

QString readableFileSizeV2(qint64 size);

QMap<QString, QVariant> mapFromJSON(json_t *json, json_error_t *error);
QString mapToJson(QMap<QString, QVariant> map);

QString defaultCcnetDir();

QString defaultDownloadDir();

// open file use native default file handler, return false if failed
bool openInNativeExtension(const QString &path);

// open file and select it in native file browser, return false if failed
bool showInGraphicalShell(const QString& path);

QString md5(const QString& s);

QUrl urlJoin(const QUrl& url, const QString& tail);

void removeDirRecursively(const QString &path);

QString dumpHexPresentation(const QByteArray &bytes);

QString dumpSslErrors(const QList<QSslError>&);

QString dumpCipher(const QSslCipher &cipher);

QString dumpCertificate(const QSslCertificate &cert);

QString dumpCertificateFingerprint(const QSslCertificate &cert,
                                   const QCryptographicHash::Algorithm &algorithm = QCryptographicHash::Md5);

void msleep(int mseconds);


QUrl includeQueryParams(const QUrl& url,
                        const QHash<QString, QString>& params);

QByteArray buildFormData(const QHash<QString, QString>& params);

int digitalCompare(const QString &left, const QString &right);

bool shouldUseFramelessWindow();

const QRect getScreenSize(int index);

QString trimNULL(QString& s);

bool openUrl(QUrl url);

#endif
