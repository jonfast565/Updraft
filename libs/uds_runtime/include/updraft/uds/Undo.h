#pragma once
#include "updraft/uds_runtime/Export.h"
#include <QJsonObject>
#include <QString>
#include <functional>

// Undo actions are small JSON objects so the journal can be persisted and replayed after a crash.
// Every action is idempotent: applying it twice, or applying it when the forward step never ran,
// leaves the same state.
//   remove_file  {path}             remove a regular file or symlink if present
//   remove_dir   {path}             rmdir if empty (non-empty = user content, left alone)
//   restore_file {path,backup,mode} copy backup over path; a missing backup is an error (data lost); set mode if >= 0
//   restore_move {from,to}          move `from` back to `to` (when `from` exists), replacing whatever is at `to`;
//                                   if neither exists the data is lost: error
//   chmod        {path,mode}
//   restore_symlink {path,target}   recreate a symlink if nothing is there
//   make_dir     {path,mode}        recreate a directory if missing
namespace updraft::uds::undo {

UPDRAFT_UDS_RUNTIME_EXPORT QJsonObject removeFile(const QString &path);
UPDRAFT_UDS_RUNTIME_EXPORT QJsonObject removeDir(const QString &path);
UPDRAFT_UDS_RUNTIME_EXPORT QJsonObject restoreFile(const QString &path, const QString &backup, int mode);
UPDRAFT_UDS_RUNTIME_EXPORT QJsonObject restoreMove(const QString &from, const QString &to);
UPDRAFT_UDS_RUNTIME_EXPORT QJsonObject chmod(const QString &path, int mode);
UPDRAFT_UDS_RUNTIME_EXPORT QJsonObject restoreSymlink(const QString &path, const QString &target);
UPDRAFT_UDS_RUNTIME_EXPORT QJsonObject makeDir(const QString &path, int mode);

// Command pattern: an undo action is data ({"k": kind, ...}) executed by the handler registered for its kind.
// New op families register their own kinds (e.g. M3's registry values) without touching this file (Open/Closed).
using UndoHandler = std::function<QString(const QJsonObject &)>;   // returns "" on success, else why it failed
UPDRAFT_UDS_RUNTIME_EXPORT void registerKind(const QString &kind, UndoHandler handler);

// Returns an empty string on success, else why it failed.
UPDRAFT_UDS_RUNTIME_EXPORT QString apply(const QJsonObject &action);

} // namespace updraft::uds::undo
