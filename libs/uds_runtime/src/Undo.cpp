#include "updraft/uds/Undo.h"
#include "updraft/core/FileModes.h"
#include "updraft/uds/FsUtil.h"
#include "updraft/uds/Registry.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QMap>

namespace updraft::uds::undo {

QJsonObject removeFile(const QString &p) { return {{"k", "remove_file"}, {"path", p}}; }
QJsonObject removeDir(const QString &p) { return {{"k", "remove_dir"}, {"path", p}}; }
QJsonObject restoreFile(const QString &p, const QString &b, int m) { return {{"k", "restore_file"}, {"path", p}, {"backup", b}, {"mode", m}}; }
QJsonObject restoreMove(const QString &f, const QString &t) { return {{"k", "restore_move"}, {"from", f}, {"to", t}}; }
QJsonObject chmod(const QString &p, int m) { return {{"k", "chmod"}, {"path", p}, {"mode", m}}; }
QJsonObject restoreSymlink(const QString &p, const QString &t) { return {{"k", "restore_symlink"}, {"path", p}, {"target", t}}; }
QJsonObject makeDir(const QString &p, int m) { return {{"k", "make_dir"}, {"path", p}, {"mode", m}}; }

namespace {

QString doRemoveFile(const QJsonObject &a)
{
    const QString p = a.value(u"path").toString();
    const QFileInfo fi(p);
    if (fsu::existsAny(p) && !fsu::removeFileOrLink(p) && !(fi.isDir() && !fi.isSymLink())) return QStringLiteral("cannot remove %1").arg(p);
    return {};
}

QString doRemoveDir(const QJsonObject &a)
{
    const QString p = a.value(u"path").toString();
    const QFileInfo fi(p);
    if (fi.isDir() && !fi.isSymLink() && QDir(p).isEmpty()) QDir().rmdir(p);   // non-empty: leave user data
    return {};
}

QString doRestoreFile(const QJsonObject &a)
{
    const QString p = a.value(u"path").toString(), b = a.value(u"backup").toString();
    // Backups are written before their journal row and deleted only after a fully successful rollback, so a
    // missing backup for an entry that is not yet "undone" means the original content is lost.
    if (!QFileInfo::exists(b)) return QStringLiteral("backup %1 is missing; the original content of %2 cannot be restored").arg(b, p);
    QString err;
    if (!fsu::copyFile(b, p, &err)) return err;
    const int mode = a.value(u"mode").toInt(-1);
    if (mode >= 0) QFile::setPermissions(p, permissionsFromMode(mode));
    return {};
}

QString doRestoreMove(const QJsonObject &a)
{
    const QString from = a.value(u"from").toString(), to = a.value(u"to").toString();
    QString err;
    if (!fsu::existsAny(from)) {
        // nothing to move back: fine if the destination is intact (operation never ran / already undone),
        // but if both are gone the data was lost
        return fsu::existsAny(to) ? QString() : QStringLiteral("neither %1 nor %2 exists; the data cannot be restored").arg(from, to);
    }
    if (fsu::existsAny(to) && !fsu::removeTree(to, &err)) return err;
    return fsu::moveTree(from, to, &err) ? QString() : err;
}

QString doChmod(const QJsonObject &a)
{
    const QString p = a.value(u"path").toString();
    if (QFileInfo::exists(p) && !QFile::setPermissions(p, permissionsFromMode(a.value(u"mode").toInt())))
        return QStringLiteral("cannot restore permissions of %1").arg(p);
    return {};
}

QString doRestoreSymlink(const QJsonObject &a)
{
    const QString p = a.value(u"path").toString();
    QString err;
    if (fsu::existsAny(p)) return {};
    if (!fsu::ensureParent(p, &err)) return err;
    return fsu::makeSymlink(a.value(u"target").toString(), p, &err) ? QString() : err;
}

QString doMakeDir(const QJsonObject &a)
{
    const QString p = a.value(u"path").toString();
    if (!QFileInfo::exists(p) && !QDir().mkpath(p)) return QStringLiteral("cannot recreate directory %1").arg(p);
    const int mode = a.value(u"mode").toInt(-1);
    if (mode >= 0) QFile::setPermissions(p, permissionsFromMode(mode));
    return {};
}

QMap<QString, UndoHandler> &handlers()
{
    static QMap<QString, UndoHandler> h = {
        {"remove_file", doRemoveFile}, {"remove_dir", doRemoveDir}, {"restore_file", doRestoreFile},
        {"restore_move", doRestoreMove}, {"chmod", doChmod}, {"restore_symlink", doRestoreSymlink}, {"make_dir", doMakeDir},
    };
    return h;
}

} // namespace

void registerKind(const QString &kind, UndoHandler handler) { handlers().insert(kind, std::move(handler)); }

QString apply(const QJsonObject &action)
{
    const QString k = action.value(u"k").toString();
    const auto it = handlers().constFind(k);
    if (it == handlers().cend()) {
        bool handled = false;
        const QString r = applyPlatformUndo(action, &handled);   // reg_value / reg_tree / service_remove
        if (handled) return r;
    }
    if (it == handlers().cend()) return QStringLiteral("unknown undo action '%1'").arg(k);
    return (*it)(action);
}

} // namespace updraft::uds::undo
