#ifndef SEAFILE_CLIENT_IGNORE_FOLDER_RULE_H
#define SEAFILE_CLIENT_IGNORE_FOLDER_RULE_H

// Header-only helpers for appending a directory rule to a library's
// seafile-ignore.txt. The daemon (seaf_repo_load_ignore_files) strips each
// line, skips '#' comments, turns "foo/" into the glob "<worktree>/foo/*" and
// matches it with GPatternSpec, where only '*' and '?' are special.

#include <QByteArray>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QSaveFile>
#include <QString>
#include <QStringList>
#include <QtGlobal>

namespace ignore_folder {

const char kIgnoreFileName[] = "seafile-ignore.txt";
// Daemon reads lines with fgets into SEAF_PATH_MAX (4096) bytes, worktree included.
const int kMaxLineBytes = 4096;
// Bounds memory on the UI thread even for a malformed or growing file.
const qint64 kMaxFileBytes = 4 * 1024 * 1024;

inline bool isLinkLike(const QFileInfo& fi)
{
#if QT_VERSION >= QT_VERSION_CHECK(5, 14, 0)
    if (fi.isJunction())
        return true;
#endif
    return fi.isSymLink();
}

inline QString canonicalRoot(const QString& worktree)
{
    if (worktree.isEmpty())
        return QString();
    QFileInfo fi(QDir::cleanPath(QDir::fromNativeSeparators(worktree)));
    if (!fi.isDir())
        return QString();
    return fi.canonicalFilePath();
}

inline bool isSafeComponent(const QString& name, bool first)
{
    if (name.isEmpty() || name == "." || name == "..")
        return false;
    if (name.at(0).isSpace() || name.at(name.size() - 1).isSpace())
        return false;
    if (first && name.at(0) == '#')
        return false;
    for (const QChar c : name) {
        ushort u = c.unicode();
        if (u < 0x20 || u == 0x7f || u == 0x2028 || u == 0x2029 ||
            c == QChar::ReplacementCharacter ||
            c == '*' || c == '?' || c == '\\' || c == '/')
            return false;
    }
    return true;
}

// Returns the rule ("a/b/") for folder inside worktree, or an empty string
// when folder is not an existing, link-free, strict descendant with a name
// the daemon would read back unambiguously.
inline QString ruleForFolder(const QString& worktree, const QString& folder)
{
    const QString root = canonicalRoot(worktree);
    if (root.isEmpty() || folder.isEmpty())
        return QString();

    const QString target = QDir::cleanPath(QDir::fromNativeSeparators(folder));
    const QString raw_root = QDir::cleanPath(QDir::fromNativeSeparators(worktree));
    QString rel;
    if (target.startsWith(root + "/"))
        rel = target.mid(root.size() + 1);
    else if (target.startsWith(raw_root + "/"))
        rel = target.mid(raw_root.size() + 1);
    else
        return QString();

    const QStringList parts = rel.split('/');
    QString cur = root;
    for (int i = 0; i < parts.size(); i++) {
        if (!isSafeComponent(parts.at(i), i == 0))
            return QString();
        cur += "/" + parts.at(i);
        QFileInfo fi(cur);
        if (isLinkLike(fi) || !fi.isDir())
            return QString();
    }
    // Catches case-folded or otherwise aliased spellings of the same folder.
    if (QFileInfo(cur).canonicalFilePath() != cur)
        return QString();

    const QString rule = rel + "/";
    if (QDir::fromNativeSeparators(worktree).toUtf8().size() + rule.toUtf8().size() + 2 >= kMaxLineBytes)
        return QString();
    return rule;
}

struct FileState {
    bool ok = false;
    bool exists = false;
    QByteArray bytes;

    bool operator==(const FileState& o) const
        { return ok == o.ok && exists == o.exists && bytes == o.bytes; }
};

inline QString ignoreFilePath(const QString& worktree)
{
    const QString root = canonicalRoot(worktree);
    return root.isEmpty() ? QString() : root + "/" + kIgnoreFileName;
}

inline FileState readIgnoreFile(const QString& worktree)
{
    FileState state;
    const QString path = ignoreFilePath(worktree);
    if (path.isEmpty())
        return state;
    QFileInfo fi(path);
    if (isLinkLike(fi))
        return state;
    if (!fi.exists()) {
        state.ok = true;
        return state;
    }
    if (!fi.isFile())
        return state;
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly))
        return state;
    state.bytes = f.read(kMaxFileBytes + 1);
    if (state.bytes.size() > kMaxFileBytes || !f.atEnd())
        return state;
    if (f.error() != QFileDevice::NoError)
        return state;
    state.ok = true;
    state.exists = true;
    return state;
}

inline bool hasRule(const QByteArray& bytes, const QString& rule)
{
    const QByteArray want = rule.toUtf8();
    for (const QByteArray& line : bytes.split('\n')) {
        if (line.trimmed() == want)
            return true;
    }
    return false;
}

// Atomically replaces the ignore file with out, but only while it still
// matches `expected`, the state the user confirmed against.
inline bool writeIgnoreFile(const QString& worktree, const QByteArray& out,
                            const FileState& expected)
{
    if (out.size() > kMaxFileBytes || !expected.ok || !(readIgnoreFile(worktree) == expected))
        return false;
    QSaveFile f(ignoreFilePath(worktree));
    if (!f.open(QIODevice::WriteOnly))
        return false;
    if (f.write(out) != out.size()) {
        f.cancelWriting();
        return false;
    }
    // An external editor can still race the final atomic rename.
    if (!(readIgnoreFile(worktree) == expected)) {
        f.cancelWriting();
        return false;
    }
    return f.commit();
}

enum AppendResult { Appended, AlreadyListed, Failed };

// Appends rule, keeping every prior byte. `expected` is the state the user
// confirmed against; any difference means someone else edited the file.
inline AppendResult appendRule(const QString& worktree, const QString& rule,
                               const FileState& expected)
{
    if (rule.isEmpty() || !rule.endsWith('/') || !expected.ok)
        return Failed;
    if (!(readIgnoreFile(worktree) == expected))
        return Failed;
    if (hasRule(expected.bytes, rule))
        return AlreadyListed;

    const QByteArray eol = expected.bytes.contains("\r\n") ? "\r\n" : "\n";
    QByteArray out = expected.bytes;
    if (!out.isEmpty() && !out.endsWith('\n'))
        out += eol;
    out += rule.toUtf8() + eol;
    return writeIgnoreFile(worktree, out, expected) ? Appended : Failed;
}

} // namespace ignore_folder

#endif // SEAFILE_CLIENT_IGNORE_FOLDER_RULE_H
