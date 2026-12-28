// +--------------------------------------------------------------------------------------------------+
// | File:        QtTestUtil.h                                                                        |
// | Description: Turns Qt's values into standard ones for tests, and reads files and folder trees    |
// |              with Qt.                                                                            |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-28                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/base/Sha256.h"

#include <QByteArray>
#include <QCryptographicHash>
#include <QDir>
#include <QDirIterator>
#include <QFile>
#include <QFileInfo>
#include <QMap>
#include <QString>
#include <QStringList>

#include <map>
#include <string>
#include <vector>

// TestUtil's helpers for Qt values: what the GUI suites (and any suite still on Qt types) pass and compare. The
// std helpers are in TestUtil.h; the Qt suites include both.

namespace updraft::test
{

// Qt test values for std APIs (UTF-8).
inline std::string u8(const QString& s)
{
    return s.toStdString();
}

inline std::string u8(const QByteArray& b)
{
    return b.toStdString();
}

inline std::string u8(const char* s)
{
    return s;
}

inline std::string u8(const std::string& s)
{
    return s;
}

inline std::vector<std::string> u8(const QStringList& l)
{
    std::vector<std::string> out;

    for (const QString& s : l)
    {
        out.push_back(s.toStdString());
    }

    return out;
}

inline std::map<std::string, std::string> u8(const QMap<QString, QString>& m)
{
    std::map<std::string, std::string> out;

    for (auto it = m.begin(); it != m.end(); ++it)
    {
        out[it.key().toStdString()] = it.value().toStdString();
    }

    return out;
}

// std results as Qt test values (a Qt value passes through), for QCOMPARE, contains() and qPrintable.
inline QString q(const std::string& s)
{
    return QString::fromStdString(s);
}

inline QString q(const QString& s)
{
    return s;
}

inline QStringList q(const std::vector<std::string>& l)
{
    QStringList out;

    for (const std::string& s : l)
    {
        out << QString::fromStdString(s);
    }

    return out;
}

inline QStringList q(const QStringList& l)
{
    return l;
}

inline QByteArray readAll(const QString& path)
{
    QFile file(path);

    return file.open(QIODevice::ReadOnly) ? file.readAll() : QByteArray();
}

// A literal path in a suite still on Qt types reads as before (the std readAll would be as good a match).
inline QByteArray readAll(const char* path)
{
    return readAll(QString::fromUtf8(path));
}

// Creates parent directories; `perm` (when non-empty) is applied after writing. Call inside QVERIFY-capable scope.
inline bool writeFile(const QString& path, const QByteArray& data, QFileDevice::Permissions perm = {})
{
    QDir().mkpath(QFileInfo(path).absolutePath());

    QFile file(path);

    if (!file.open(QIODevice::WriteOnly))
    {
        return false;
    }

    file.write(data);
    file.close();

    if (perm)
    {
        file.setPermissions(perm);
    }

    return true;
}

// path -> "type size sha mode"; symlinks record their target. Used to assert "filesystem identical" after rollback.
inline QMap<QString, QString> snapshot(const QString& root)
{
    QMap<QString, QString> s;

    QDirIterator it(root, QDir::AllEntries | QDir::NoDotAndDotDot | QDir::Hidden | QDir::System,
                    QDirIterator::Subdirectories);
    while (it.hasNext())
    {
        it.next();

        const QFileInfo fi = it.fileInfo();
        const QString rel = fi.filePath().mid(root.size());

        if (fi.isSymLink())
        {
            s[rel] = "link " + fi.symLinkTarget();
            continue;
        }

        if (fi.isDir())
        {
            s[rel] = QString("dir %1").arg(int(fi.permissions()), 0, 16);
            continue;
        }

        QFile file(fi.filePath());

        if (!file.open(QIODevice::ReadOnly))
        {
            continue;
        }

        s[rel] =
            QString("file %1 %2 %3")
                .arg(fi.size())
                .arg(QString::fromLatin1(QCryptographicHash::hash(file.readAll(), QCryptographicHash::Sha256).toHex()))
                .arg(int(fi.permissions()), 0, 16);
    }

    return s;
}

} // namespace updraft::test
