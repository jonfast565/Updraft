#pragma once
#include "updraft/uds/Files.h"

#include "updraft/core/FileModes.h"

#include <QByteArray>
#include <QFileDevice>
#include <QString>
#include <QStringList>

// The Qt face of uds::Files for ops not yet on std strings; it goes away as they move over.
namespace updraft::uds::fsu {

inline std::string u8(const QString &q) { return q.toStdString(); }
inline bool carry(bool ok, const std::string &why, QString *err)
{
    if (!ok && err) *err = QString::fromStdString(why);
    return ok;
}

inline QFileDevice::Permissions fromMode(int mode) { return permissionsFromMode(mode); }
inline int toMode(QFileDevice::Permissions p) { return modeFromPermissions(p); }
inline int modeOf(const QString &path) { return Files::modeOf(u8(path)); }
inline bool isInside(const QString &child, const QString &root) { return Files::isInside(u8(child), u8(root)); }
inline bool existsAny(const QString &path) { return Files::existsAny(u8(path)); }
inline QStringList missingDirs(const QString &dir)
{
    QStringList l;
    for (const std::string &d : Files::missingDirs(u8(dir))) l << QString::fromStdString(d);
    return l;
}
inline bool removeFileOrLink(const QString &path) { return Files::removeFileOrLink(u8(path)); }
inline bool deleteAtReboot(const QString &path) { return Files::deleteAtReboot(u8(path)); }
inline QString readLink(const QString &path) { return QString::fromStdString(Files::readLink(u8(path))); }

inline bool moveTree(const QString &a, const QString &b, QString *err)
{
    std::string why;
    return carry(Files::moveTree(u8(a), u8(b), &why), why, err);
}
inline bool copyTree(const QString &a, const QString &b, QString *err)
{
    std::string why;
    return carry(Files::copyTree(u8(a), u8(b), &why), why, err);
}
inline bool copyFileDurable(const QString &a, const QString &b, QString *err)
{
    std::string why;
    return carry(Files::copyFileDurable(u8(a), u8(b), &why), why, err);
}
inline bool copyFile(const QString &a, const QString &b, QString *err)
{
    std::string why;
    return carry(Files::copyFile(u8(a), u8(b), &why), why, err);
}
inline bool makeSymlink(const QString &a, const QString &b, QString *err)
{
    std::string why;
    return carry(Files::makeSymlink(u8(a), u8(b), &why), why, err);
}

inline bool ensureParent(const QString &path, QString *err)
{
    std::string why;
    return carry(Files::ensureParent(u8(path), &why), why, err);
}
inline bool removeTree(const QString &path, QString *err)
{
    std::string why;
    return carry(Files::removeTree(u8(path), &why), why, err);
}
inline bool syncFile(const QString &path, QString *err)
{
    std::string why;
    return carry(Files::syncFile(u8(path), &why), why, err);
}
inline bool installFile(const QString &src, const QString &dest, const QString &expectedSha256, int mode, QString *err,
                        const std::function<void(qint64)> &onChunk = {})
{
    std::string why;
    return carry(Files::installFile(u8(src), u8(dest), u8(expectedSha256), mode, &why, onChunk), why, err);
}
inline bool writeFile(const QString &path, const QByteArray &data, int keepMode, QString *err)
{
    std::string why;
    return carry(Files::writeFile(u8(path), std::string_view(data.constData(), std::size_t(data.size())), keepMode, &why), why, err);
}
inline bool readFileLimited(const QString &path, qint64 maxBytes, QByteArray *out, QString *err)
{
    std::string why, data;
    if (!carry(Files::readFileLimited(u8(path), maxBytes, &data, &why), why, err)) return false;
    *out = QByteArray::fromStdString(data);
    return true;
}

} // namespace updraft::uds::fsu
