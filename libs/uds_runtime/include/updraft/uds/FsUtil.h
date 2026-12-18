#pragma once
#include "updraft/uds_runtime/Export.h"
#include <QFileDevice>
#include <QString>

#include <functional>
#include <QStringList>

// Small filesystem helpers shared by ops and undo actions (internal).
namespace updraft::uds::fsu {

UPDRAFT_UDS_RUNTIME_EXPORT QFileDevice::Permissions fromMode(int mode);
UPDRAFT_UDS_RUNTIME_EXPORT int toMode(QFileDevice::Permissions p);
UPDRAFT_UDS_RUNTIME_EXPORT int modeOf(const QString &path);                        // -1 if missing

UPDRAFT_UDS_RUNTIME_EXPORT bool isInside(const QString &child, const QString &root); // canonical-prefix check
UPDRAFT_UDS_RUNTIME_EXPORT QStringList missingDirs(const QString &dir);            // non-existing ancestors, top-down, including `dir`
UPDRAFT_UDS_RUNTIME_EXPORT bool ensureParent(const QString &path, QString *err);

UPDRAFT_UDS_RUNTIME_EXPORT bool moveTree(const QString &from, const QString &to, QString *err);   // rename, falling back to copy+remove
UPDRAFT_UDS_RUNTIME_EXPORT bool copyTree(const QString &from, const QString &to, QString *err);   // keeps permissions
UPDRAFT_UDS_RUNTIME_EXPORT bool removeTree(const QString &path, QString *err);
// Flush a file (and its directory entry) to stable storage. Journal backups use this so a power cut between "backup
// written" and "original overwritten" cannot leave the only copy of the old bytes in the page cache.
UPDRAFT_UDS_RUNTIME_EXPORT bool syncFile(const QString &path, QString *err);
UPDRAFT_UDS_RUNTIME_EXPORT bool copyFileDurable(const QString &from, const QString &to, QString *err);   // copyFile + syncFile
UPDRAFT_UDS_RUNTIME_EXPORT bool copyFile(const QString &from, const QString &to, QString *err);  // overwrites, keeps permissions
UPDRAFT_UDS_RUNTIME_EXPORT bool removeFileOrLink(const QString &path);                            // regular file or symlink only
UPDRAFT_UDS_RUNTIME_EXPORT bool existsAny(const QString &path);                                   // file, dir or (dangling) symlink

// Streams src into dest through QSaveFile (atomic replace) while hashing; commits only if the
// digest matches `expectedSha256` (when non-empty). `mode` < 0 keeps the default permissions. `onChunk` is told
// the size of every chunk written (1 MiB at most), for progress.
UPDRAFT_UDS_RUNTIME_EXPORT bool installFile(const QString &src, const QString &dest, const QString &expectedSha256, int mode, QString *err,
                                            const std::function<void(qint64)> &onChunk = {});

// Ask the OS to delete `path` at the next restart (Windows MoveFileEx; elsewhere returns false: nothing to schedule).
UPDRAFT_UDS_RUNTIME_EXPORT bool deleteAtReboot(const QString &path);

UPDRAFT_UDS_RUNTIME_EXPORT QString readLink(const QString &path);                                  // raw link text ("" if not a link)
UPDRAFT_UDS_RUNTIME_EXPORT bool makeSymlink(const QString &target, const QString &linkPath, QString *err);
// Atomic write (QSaveFile). keepMode >= 0 re-applies that permission set after the replace.
UPDRAFT_UDS_RUNTIME_EXPORT bool writeFile(const QString &path, const QByteArray &data, int keepMode, QString *err);
UPDRAFT_UDS_RUNTIME_EXPORT bool readFileLimited(const QString &path, qint64 maxBytes, QByteArray *out, QString *err);

} // namespace updraft::uds::fsu
