#pragma once
#include <QCryptographicHash>
#include <QDir>
#include <QDirIterator>
#include <QFile>
#include <QFileInfo>
#include <QMap>
#include <QTest>
#include <functional>
#include <map>
#include <string>
#include <optional>

namespace updraft::test {

// Qt test values for std APIs (UTF-8).
inline std::string u8(const QString &s) { return s.toStdString(); }
inline std::string u8(const QByteArray &b) { return b.toStdString(); }
inline std::string u8(const char *s) { return s; }
inline std::string u8(const std::string &s) { return s; }
inline std::map<std::string, std::string> u8(const QMap<QString, QString> &m)
{
    std::map<std::string, std::string> out;
    for (auto it = m.begin(); it != m.end(); ++it) out[it.key().toStdString()] = it.value().toStdString();
    return out;
}

// Runs an async API taking a completion callback and spins the event loop until it fires.
template <typename T>
std::optional<T> await(const std::function<void(std::function<void(T)>)> &start, int timeoutMs = 15000)
{
    std::optional<T> out;
    start([&out](T r) { out.emplace(std::move(r)); });
    (void)QTest::qWaitFor([&] { return out.has_value(); }, timeoutMs);
    return out;
}

inline QByteArray readAll(const QString &path)
{
    QFile f(path);
    return f.open(QIODevice::ReadOnly) ? f.readAll() : QByteArray();
}

// Creates parent directories; `perm` (when non-empty) is applied after writing. Call inside QVERIFY-capable scope.
inline bool writeFile(const QString &path, const QByteArray &data, QFileDevice::Permissions perm = {})
{
    QDir().mkpath(QFileInfo(path).absolutePath());
    QFile f(path);
    if (!f.open(QIODevice::WriteOnly)) return false;
    f.write(data);
    f.close();
    if (perm) f.setPermissions(perm);
    return true;
}

// path -> "type size sha mode"; symlinks record their target. Used to assert "filesystem identical" after rollback.
inline QMap<QString, QString> snapshot(const QString &root)
{
    QMap<QString, QString> s;
    QDirIterator it(root, QDir::AllEntries | QDir::NoDotAndDotDot | QDir::Hidden | QDir::System, QDirIterator::Subdirectories);
    while (it.hasNext()) {
        it.next();
        const QFileInfo fi = it.fileInfo();
        const QString rel = fi.filePath().mid(root.size());
        if (fi.isSymLink()) { s[rel] = "link " + fi.symLinkTarget(); continue; }
        if (fi.isDir()) { s[rel] = QString("dir %1").arg(int(fi.permissions()), 0, 16); continue; }
        QFile f(fi.filePath());
        if (!f.open(QIODevice::ReadOnly)) continue;
        s[rel] = QString("file %1 %2 %3").arg(fi.size()).arg(QString::fromLatin1(QCryptographicHash::hash(f.readAll(), QCryptographicHash::Sha256).toHex())).arg(int(fi.permissions()), 0, 16);
    }
    return s;
}

} // namespace updraft::test
