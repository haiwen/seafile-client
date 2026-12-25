#ifndef SEAFILE_CLIENT_EXCLUSION_RULES_H
#define SEAFILE_CLIENT_EXCLUSION_RULES_H

// Header-only helpers for editing a whole seafile-ignore.txt as text and for
// previewing which paths its rules exclude, mirroring the daemon's
// seaf_repo_load_ignore_files / seaf_repo_check_ignore_file.

#include <QByteArray>
#include <QCoreApplication>
#include <QDir>
#include <QString>
#include <QStringList>
#include <QVector>

#include "ignore-folder-rule.h"

namespace ignore_folder {

struct DecodedRules {
    bool ok = false;
    QString text;          // lines joined with '\n'
    QByteArray eol = "\n"; // newline style to write back
};

// Refuses bytes the editor could not round-trip: invalid UTF-8, NUL or a
// lone '\r' (the daemon's fgets would not treat it as a line break).
inline DecodedRules decodeRules(const QByteArray& bytes)
{
    DecodedRules d;
    const QString text = QString::fromUtf8(bytes);
    if (text.toUtf8() != bytes || bytes.contains('\0'))
        return d;
    if (bytes.contains("\r\n"))
        d.eol = "\r\n";
    d.text = text;
    d.text.replace("\r\n", "\n");
    if (d.text.contains('\r'))
        return d;
    d.ok = true;
    return d;
}

inline QByteArray encodeRules(const QString& text, const QByteArray& eol)
{
    QByteArray out = text.toUtf8();
    if (eol != "\n")
        out.replace("\n", eol);
    return out;
}

// True when every line reads back as the same single rule in the daemon.
inline bool validateRules(const QString& worktree, const QString& text, const QByteArray& eol)
{
    if (encodeRules(text, eol).size() > kMaxFileBytes)
        return false;
    const int root_bytes = QDir::fromNativeSeparators(worktree).toUtf8().size();
    for (const QString& line : text.split('\n')) {
        for (const QChar c : line) {
            const ushort u = c.unicode();
            if (u == 0 || u == '\r' || u == 0x2028 || u == 0x2029 ||
                c == QChar::ReplacementCharacter)
                return false;
        }
        if (root_bytes + line.toUtf8().size() + eol.size() + 2 >= kMaxLineBytes)
            return false;
    }
    return true;
}

// g_strstrip: ASCII whitespace only.
inline QString stripAscii(const QString& s)
{
    auto ws = [](QChar c) { return c == ' ' || (c >= '\t' && c <= '\r'); };
    int b = 0, e = s.size();
    while (b < e && ws(s.at(b))) b++;
    while (e > b && ws(s.at(e - 1))) e--;
    return s.mid(b, e - b);
}

// GPatternSpec: '*' is any run (slashes included), '?' one character.
inline bool globMatch(const QString& pattern, const QString& str)
{
    const QVector<uint> p = pattern.toUcs4(), s = str.toUcs4();
    int pi = 0, si = 0, star = -1, mark = 0;
    while (si < s.size()) {
        if (pi < p.size() && (p[pi] == '?' || (p[pi] != '*' && p[pi] == s[si]))) {
            pi++; si++;
        } else if (pi < p.size() && p[pi] == '*') {
            star = pi++; mark = si;
        } else if (star >= 0) {
            pi = star + 1; si = ++mark;
        } else {
            return false;
        }
    }
    while (pi < p.size() && p[pi] == '*') pi++;
    return pi == p.size();
}

inline QStringList daemonPatterns(const QString& worktree, const QString& text)
{
    const QString root = QDir::fromNativeSeparators(worktree);
    QStringList out;
    for (const QString& raw : text.split('\n')) {
        const QString line = stripAscii(raw);
        if (line.isEmpty() || line.at(0) == '#')
            continue;
        out << root + "/" + line + (line.endsWith('/') ? "*" : "");
    }
    return out;
}

// rel is relative to the library; a trailing '/' marks a folder. Like the
// daemon's walk, a path is ignored when it or any parent folder matches.
inline bool isPathIgnored(const QString& worktree, const QString& text, const QString& rel)
{
    const QString path = QDir::fromNativeSeparators(rel.trimmed());
    QStringList parts = path.split('/');
    parts.removeAll(QString());
    if (parts.isEmpty())
        return false;
    const QStringList patterns = daemonPatterns(worktree, text);
    QString cur = QDir::fromNativeSeparators(worktree);
    for (int i = 0; i < parts.size(); i++) {
        cur += "/" + parts.at(i);
        const bool dir = i + 1 < parts.size() || path.endsWith('/');
        const QString probe = dir ? cur + "/" : cur;
        for (const QString& p : patterns) {
            if (globMatch(p, probe))
                return true;
        }
    }
    return false;
}

struct Preset {
    const char *name;
    QStringList folders;
};

inline QVector<Preset> developerPresets()
{
    return {
        { QT_TRANSLATE_NOOP("ManageExclusionsDialog", "JavaScript"), { "node_modules", ".next", ".turbo" } },
        { QT_TRANSLATE_NOOP("ManageExclusionsDialog", "Python"), { ".venv", "__pycache__", ".pytest_cache" } },
        { QT_TRANSLATE_NOOP("ManageExclusionsDialog", "Rust"), { "target" } },
        { QT_TRANSLATE_NOOP("ManageExclusionsDialog", "Apple"), { "DerivedData", ".build" } },
        { QT_TRANSLATE_NOOP("ManageExclusionsDialog", "CMake"), { "CMakeFiles" } },
    };
}

// Appends "name/" (library root) and "*/name/" (any depth) for each folder
// not already listed, leaving every existing line untouched.
inline QString addFolderRules(const QString& text, const QStringList& folders)
{
    QString out = text;
    for (const QString& folder : folders) {
        for (const QString& rule : { folder + "/", "*/" + folder + "/" }) {
            if (hasRule(out.toUtf8(), rule))
                continue;
            if (!out.isEmpty() && !out.endsWith('\n'))
                out += '\n';
            out += rule + '\n';
        }
    }
    return out;
}

// Suggests a rule for a change burst reported in folder (library relative,
// "." for the root): the first developer preset folder on the path, else the
// folder itself. Empty when ruleForFolder would refuse it.
inline QString suggestedBurstRule(const QString& worktree, const QString& folder)
{
    const QStringList parts = QDir::fromNativeSeparators(folder).split('/', Qt::SkipEmptyParts);
    if (parts.isEmpty() || parts == QStringList{"."})
        return QString();
    QStringList known;
    for (const Preset& preset : developerPresets())
        known << preset.folders;
    int n = parts.size();
    for (int i = 0; i < parts.size(); i++) {
        if (known.contains(parts.at(i))) {
            n = i + 1;
            break;
        }
    }
    return ruleForFolder(worktree, worktree + "/" + parts.mid(0, n).join('/'));
}

} // namespace ignore_folder

#endif // SEAFILE_CLIENT_EXCLUSION_RULES_H
