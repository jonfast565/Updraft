#include "updraft/core/QtText.h"
#include "updraft/uds/FsUtil.h"
#include "updraft/uds/OpApi.h"
#include "updraft/uds/Undo.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>

namespace updraft::uds {

bool OpEnv::isBusy(const QString &p) const
{
    const QString c = QDir::cleanPath(p);
    for (const QString &b : opt.fault.busyPaths)
        if (QDir::cleanPath(b) == c) return true;
    return false;
}

QString OpEnv::asideName(const QString &p)
{
    for (int n = 1;; ++n) {
        const QString cand = QStringLiteral("%1.updraft-old-%2").arg(p).arg(n);
        if (!QFileInfo::exists(cand)) return cand;
    }
}

void OpEnv::deferCleanup(const QString &aside)
{
    if (!isBusy(aside) && !isBusy(aside.left(aside.lastIndexOf(QStringLiteral(".updraft-old-")))) && QFile::remove(aside)) return;
    logInstall(QStringLiteral("pending_delete"), aside);
    fsu::deleteAtReboot(aside);
    setVar(QStringLiteral("REBOOT_REQUIRED"), QStringLiteral("1"));
    warnings << QStringLiteral("%1 is in use; the old copy will be removed after a restart").arg(aside);
}

QString OpEnv::path(const QString &p) const
{
    QString n = normalizePath(p);
    const bool absolute = QFileInfo(n).isAbsolute() || (n.size() > 1 && n[1] == u':');
    if (!absolute) {
        const QString base = outDir().isEmpty() ? var(QStringLiteral("INSTDIR")) : outDir();
        n = base + u'/' + n;
    }
    return QDir::cleanPath(n);
}

void OpEnv::done()
{
    journal.markDone(lastSeq);
    for (const QString &d : pendingDirs) logInstall(QStringLiteral("dir"), d);
    pendingDirs.clear();
}

bool OpEnv::record(const QString &op, const QStringList &args, const Undo::List &undo, bool irreversible)
{
    pendingDirs.clear();
    lastSeq = journal.begin(op.toStdString(), QtText::toStd(args), undo, irreversible);
    if (lastSeq == 0) {
        journalError = QStringLiteral("cannot write the install journal");
        return false;
    }
    const int thisRow = rows++;
    if (opt.fault.crashAtRow >= 0 && opt.fault.crashAtRow == thisRow) {
        crashed = true;
        return false;
    }
    if (opt.fault.crashAtOp == opIndex && opt.fault.crashBeforeExecute) {
        crashed = true;
        return false;
    }
    return true;
}

OpOutcome OpEnv::abortOutcome() const
{
    OpOutcome o;
    o.ok = false;
    o.crash = crashed;
    o.error = crashed ? QStringLiteral("injected crash") : journalError;
    return o;
}

bool OpEnv::protectFile(const QString &path, Undo::List *undo, QString *err)
{
    const QFileInfo fi(path);
    if (fi.isSymLink()) {
        if (err) *err = QStringLiteral("%1 is a symlink; refusing to overwrite").arg(path);
        return false;
    }
    if (fi.isDir()) {
        if (err) *err = QStringLiteral("%1 is a directory").arg(path);
        return false;
    }
    if (fi.exists()) {
        const QString backup = QtText::fromStd(journal.newBackupPath(fi.fileName().toStdString()));
        if (!fsu::copyFileDurable(path, backup, err)) return false;
        undo->push_back(Undo::restoreFile(path.toStdString(), backup.toStdString(), fsu::toMode(fi.permissions())));
    } else {
        undo->push_back(Undo::removeFile(path.toStdString()));
    }
    return true;
}

bool OpEnv::beginWrite(const QString &op, const QStringList &args, const QString &path, bool *existed, OpOutcome *out)
{
    Undo::List undo;
    QStringList created;
    QString err;
    addDirUndo(QFileInfo(path).absolutePath(), &undo, &created);
    *existed = fsu::existsAny(path);
    if (!protectFile(path, &undo, &err)) { *out = OpOutcome::fail(err); return false; }
    if (!record(op, args, undo)) { *out = abortOutcome(); return false; }
    pendingDirs = created;
    return true;
}

QStringList OpEnv::newDirs(const QString &dir) const { return fsu::missingDirs(dir); }

void OpEnv::addDirUndo(const QString &dir, Undo::List *undo, QStringList *created) const
{
    for (const QString &d : fsu::missingDirs(dir)) {
        if (created->contains(d)) continue;
        created->append(d);
        undo->push_back(Undo::removeDir(d.toStdString()));
    }
}

} // namespace updraft::uds
