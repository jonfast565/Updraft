#include "updraft/core/QtText.h"
#include "updraft/uds/FsUtil.h"
#include "BuiltinOps.h"
#include "updraft/uds/Undo.h"
#include "updraft/core/Progress.h"

#include <QDir>
#include <QDirIterator>
#include <QFile>
#include <QFileInfo>

namespace updraft::uds {

namespace {

// Byte progress across the files of one op (File with many entries, CopyFiles /r), passed to the host throttled.
struct StepBytes {
    Host &host;
    qint64 total = 0;
    qint64 done = 0;
    ProgressThrottle throttle{100};
    void add(qint64 n, const QString &item)
    {
        done += n;
        if (throttle.due()) host.stepProgress(done, total, item);
    }
    void finish(const QString &item) { if (total > 0) host.stepProgress(total, total, item); }
};

bool isDangerousRoot(const OpEnv &env, const QString &p)
{
    const QString c = QDir::cleanPath(p);
    if (c.isEmpty() || c == u"/" || c == u"." || c == QtText::fromStd(env.sys.home)) return true;
    if (c.size() == 3 && c[1] == u':' && c[2] == u'/') return true; // drive root
    if (c.size() == 2 && c[1] == u':') return true;
    return c.count(u'/') < 2 && !c.contains(u':');   // "/usr", "/opt"
}

bool insideInstDir(const OpEnv &env, const QString &p)
{
    const QString inst = QDir::cleanPath(env.var(QStringLiteral("INSTDIR")));
    return !inst.isEmpty() && (p == inst || p.startsWith(inst + u'/'));
}

// Creates the directory chain for `dir` with undo records; each created level is logged for the uninstaller.
OpOutcome makeDirs(OpEnv &env, const QString &op, const QString &dir)
{
    const QStringList missing = fsu::missingDirs(dir);
    Undo::List undo;
    for (const QString &d : missing) undo.push_back(Undo::removeDir(d.toStdString()));
    if (!env.record(op, {dir}, undo)) return env.abortOutcome();
    if (!QDir().mkpath(dir) && !QFileInfo(dir).isDir()) return OpOutcome::fail(QStringLiteral("cannot create directory %1").arg(dir));
    env.done();
    for (const QString &d : missing) env.logInstall(QStringLiteral("dir"), d);
    if (missing.isEmpty() && insideInstDir(env, dir)) env.logInstall(QStringLiteral("dir"), dir);
    return {};
}

// One file placed on disk with full journaling. `sha` may be empty (no verification).
OpOutcome placeFile(OpEnv &env, const QString &op, const QString &src, const QString &dest, const QString &sha, int mode,
                    StepBytes *meter = nullptr)
{
    const QString item = QFileInfo(dest).fileName();
    qint64 written = 0;
    const auto onChunk = [&](qint64 n) { written += n; if (meter) meter->add(n, item); };
    Undo::List undo;
    QStringList created;
    QString err;
    env.addDirUndo(QFileInfo(dest).absolutePath(), &undo, &created);
    const bool existed = fsu::existsAny(dest);
    if (!env.protectFile(dest, &undo, &err)) return OpOutcome::fail(err);
    // A locked file (a running executable) cannot be overwritten, but it can be renamed: move the old one aside,
    // write the new one, and leave the old one to be deleted once nothing holds it (or after a restart).
    QString aside;
    if (existed && QFileInfo(dest).isFile() && !QFileInfo(dest).isSymLink() && env.isBusy(dest)) {
        aside = OpEnv::asideName(dest);
        undo.push_back(Undo::removeFile(aside.toStdString()));
    }
    if (!env.record(op, {dest}, undo)) return env.abortOutcome();
    if (!aside.isEmpty() && !QFile::rename(dest, aside)) return OpOutcome::fail(QStringLiteral("cannot move locked file %1 aside").arg(dest));
    if (!fsu::installFile(src, dest, sha, mode, &err, onChunk)) {
        // Real locks: the direct replace failed although the file exists; retry through the rename route.
        if (aside.isEmpty() && existed && QFileInfo(dest).isFile() && !err.contains(u"checksum")) {
            aside = OpEnv::asideName(dest);
            if (QFile::rename(dest, aside)) {
                err.clear();
                if (meter) meter->done -= written;   // the retry writes it all again
                written = 0;
                if (!fsu::installFile(src, dest, sha, mode, &err, onChunk)) { QFile::rename(aside, dest); return OpOutcome::fail(err); }
            } else {
                aside.clear();
                return OpOutcome::fail(err);
            }
        } else {
            return OpOutcome::fail(err);
        }
    }
    env.done();
    if (!aside.isEmpty()) env.deferCleanup(aside);
    for (const QString &d : created) env.logInstall(QStringLiteral("dir"), d);
    env.logInstall(QStringLiteral("file"), dest, sha);
    Q_UNUSED(existed);
    return {};
}

bool safeRelative(const QString &rel)
{
    if (rel.isEmpty() || rel.startsWith(u'/') || rel.contains(u'\\') || (rel.size() >= 2 && rel[1] == u':')) return false;
    for (const QString &part : rel.split(u'/'))
        if (part.isEmpty() || part == u"." || part == u"..") return false;
    return true;
}

OpOutcome opSetOutPath(OpEnv &env, const OpArgs &a)
{
    const QString p = env.path(a.a[0]);
    OpOutcome o = makeDirs(env, QStringLiteral("SetOutPath"), p);
    if (!o.ok || o.crash) return o;
    env.setVar(QStringLiteral("OUTDIR"), p);
    return o;
}

OpOutcome opFile(OpEnv &env, const OpArgs &, const Instr &in)
{
    if (env.opt.payloadDir.isEmpty()) return OpOutcome::fail(QStringLiteral("File needs a payload directory (none given)"));
    const QString outDir = env.outDir().isEmpty() ? env.var(QStringLiteral("INSTDIR")) : env.outDir();
    StepBytes meter{env.host};
    for (const QJsonValue &v : in.data.toArray()) {
        const QString rel = v.toObject().value(u"src").toString();
        if (!rel.isEmpty()) meter.total += std::max<qint64>(0, QFileInfo(env.opt.payloadDir + u'/' + rel).size());
    }
    QString last;
    for (const QJsonValue &v : in.data.toArray()) {
        const QJsonObject e = v.toObject();
        if (e.contains(u"dir")) {
            const OpOutcome o = makeDirs(env, QStringLiteral("File"), QDir::cleanPath(outDir + u'/' + e.value(u"dir").toString()));
            if (!o.ok || o.crash) return o;
            continue;
        }
        const QString rel = e.value(u"src").toString();
        const QString src = QDir::cleanPath(env.opt.payloadDir + u'/' + rel);
        // The compiler already rejects traversal; re-check at run time because the IR is just a file.
        if (!safeRelative(rel))
            return OpOutcome::fail(QStringLiteral("File source '%1' is not a relative payload path").arg(rel));
        if (QFileInfo(src).isSymLink() || !QFileInfo(src).isFile() || !fsu::isInside(src, env.opt.payloadDir))
            return OpOutcome::fail(QStringLiteral("File source '%1' is missing or outside the payload").arg(rel));
        const QString dest = QDir::cleanPath(outDir + u'/' + e.value(u"dest").toString());
        const OpOutcome o = placeFile(env, QStringLiteral("File"), src, dest, e.value(u"sha256").toString(), e.value(u"mode").toInt(-1), &meter);
        if (!o.ok || o.crash) return o;
        last = QFileInfo(dest).fileName();
    }
    meter.finish(last);
    return {};
}

OpOutcome opDelete(OpEnv &env, const OpArgs &a)
{
    OpOutcome crash;
    QString err;
    const QString p = env.path(a.a[0]);
    if (QFileInfo(p).isDir() && !QFileInfo(p).isSymLink())
        return OpOutcome::fail(QStringLiteral("%1 is a directory (use RMDir)").arg(p));
    if (!removePathJournaled(env, QStringLiteral("Delete"), p, &err, &crash)) return crash.crash || !crash.ok ? crash : OpOutcome::fail(err);
    return {};
}

OpOutcome opRMDir(OpEnv &env, const OpArgs &a)
{
    const QString p = env.path(a.a[0]);
    const QFileInfo fi(p);
    if (!fi.exists() && !fi.isSymLink()) return {};
    if (!fi.isDir() || fi.isSymLink()) return OpOutcome::fail(QStringLiteral("%1 is not a directory").arg(p));
    QString err;
    if (!a.flag(QStringLiteral("r"))) {
        bool nonEmpty = false;
        OpOutcome crash;
        if (!removeEmptyDirJournaled(env, p, &nonEmpty, &err, &crash)) return !crash.ok ? crash : OpOutcome::fail(err);
        if (nonEmpty) return OpOutcome::fail(QStringLiteral("directory %1 is not empty (use /r)").arg(p));
        return {};
    }
    if (isDangerousRoot(env, p)) return OpOutcome::fail(QStringLiteral("refusing to recursively remove %1").arg(p));
    const QString backup = QtText::fromStd(env.journal.newBackupPath(fi.fileName().toStdString()));
    if (!env.record(QStringLiteral("RMDir"), {p}, Undo::List{Undo::restoreMove(backup.toStdString(), p.toStdString())})) return env.abortOutcome();
    if (!fsu::moveTree(p, backup, &err)) return OpOutcome::fail(err);
    env.done();
    forgetInstalled(env, p);
    return {};
}

OpOutcome opRename(OpEnv &env, const OpArgs &a)
{
    const QString from = env.path(a.a[0]), to = env.path(a.a[1]);
    QString err;
    if (!fsu::existsAny(from)) return OpOutcome::fail(QStringLiteral("%1 does not exist").arg(from));
    if (fsu::existsAny(to)) return OpOutcome::fail(QStringLiteral("rename target %1 already exists").arg(to));
    Undo::List undo;
    QStringList created;
    env.addDirUndo(QFileInfo(to).absolutePath(), &undo, &created);
    undo.push_back(Undo::restoreMove(to.toStdString(), from.toStdString()));
    if (!env.record(QStringLiteral("Rename"), {from, to}, undo)) return env.abortOutcome();
    if (!fsu::moveTree(from, to, &err)) return OpOutcome::fail(err);
    env.done();
    const std::string f = from.toStdString(), t = to.toStdString();
    for (InstallLogEntry &e : env.installLog)
        if (e.target == f) e.target = t;
        else if (e.target.starts_with(f + '/')) e.target = t + e.target.substr(f.size());
    return {};
}

OpOutcome opCopyFiles(OpEnv &env, const OpArgs &a)
{
    const QString src = env.path(a.a[0]);
    QString dst = env.path(a.a[1]);
    const QFileInfo si(src);
    if (!si.exists()) return OpOutcome::fail(QStringLiteral("%1 does not exist").arg(src));
    if (si.isSymLink()) return OpOutcome::fail(QStringLiteral("refusing to copy symlink %1").arg(src));
    if (si.isFile()) {
        if (QFileInfo(dst).isDir()) dst = dst + u'/' + si.fileName();
        return placeFile(env, QStringLiteral("CopyFiles"), src, dst, {}, fsu::modeOf(src));
    }
    if (!a.flag(QStringLiteral("r"))) return OpOutcome::fail(QStringLiteral("%1 is a directory (use /r)").arg(src));
    if (dst == src || dst.startsWith(src + u'/')) return OpOutcome::fail(QStringLiteral("cannot copy %1 into itself").arg(src));
    OpOutcome o = makeDirs(env, QStringLiteral("CopyFiles"), dst);
    if (!o.ok || o.crash) return o;
    QStringList files;
    QStringList dirs;
    QDirIterator it(src, QDir::AllEntries | QDir::NoDotAndDotDot | QDir::Hidden | QDir::System, QDirIterator::Subdirectories);
    while (it.hasNext()) {
        it.next();
        const QFileInfo fi = it.fileInfo();
        if (fi.isSymLink()) return OpOutcome::fail(QStringLiteral("refusing to copy symlink %1").arg(fi.filePath()));
        (fi.isDir() ? dirs : files) << fi.filePath().mid(src.size() + 1);
    }
    dirs.sort();
    files.sort();
    for (const QString &d : dirs) {
        o = makeDirs(env, QStringLiteral("CopyFiles"), dst + u'/' + d);
        if (!o.ok || o.crash) return o;
    }
    StepBytes meter{env.host};
    for (const QString &f : files) meter.total += QFileInfo(src + u'/' + f).size();
    for (const QString &f : files) {
        o = placeFile(env, QStringLiteral("CopyFiles"), src + u'/' + f, dst + u'/' + f, {}, fsu::modeOf(src + u'/' + f), &meter);
        if (!o.ok || o.crash) return o;
    }
    meter.finish(files.isEmpty() ? QString() : QFileInfo(files.last()).fileName());
    return {};
}

OpOutcome opCreateDirectory(OpEnv &env, const OpArgs &a)
{
    return makeDirs(env, QStringLiteral("CreateDirectory"), env.path(a.a[0]));
}

OpOutcome opChmod(OpEnv &env, const OpArgs &a)
{
    const QString p = env.path(a.a[0]);
    bool ok = false;
    const int mode = a.a[1].toInt(&ok, 8);
    if (!ok || mode < 0 || mode > 07777) return OpOutcome::fail(QStringLiteral("invalid octal mode '%1'").arg(a.a[1]));
    const QFileInfo fi(p);
    if (!fi.exists()) return OpOutcome::fail(QStringLiteral("%1 does not exist").arg(p));
    if (!env.record(QStringLiteral("Chmod"), {p, a.a[1]}, Undo::List{Undo::chmod(p.toStdString(), fsu::toMode(fi.permissions()))})) return env.abortOutcome();
    if (!QFile::setPermissions(p, fsu::fromMode(mode))) return OpOutcome::fail(QStringLiteral("cannot change permissions of %1").arg(p));
    env.done();
    return {};
}

OpOutcome opSymlink(OpEnv &env, const OpArgs &a)
{
    const QString target = a.a[0];   // kept exactly as written (may be relative)
    const QString link = env.path(a.a[1]);
    QString err;
    if (fsu::existsAny(link)) {
        if (QFileInfo(link).isSymLink() && fsu::readLink(link) == target) {
            env.logInstall(QStringLiteral("symlink"), link);
            return {};
        }
        return OpOutcome::fail(QStringLiteral("%1 already exists").arg(link));
    }
    Undo::List undo;
    QStringList created;
    env.addDirUndo(QFileInfo(link).absolutePath(), &undo, &created);
    undo.push_back(Undo::removeFile(link.toStdString()));
    if (!env.record(QStringLiteral("Symlink"), {target, link}, undo)) return env.abortOutcome();
    if (!fsu::ensureParent(link, &err) || !fsu::makeSymlink(target, link, &err)) return OpOutcome::fail(err);
    env.done();
    for (const QString &d : created) env.logInstall(QStringLiteral("dir"), d);
    env.logInstall(QStringLiteral("symlink"), link);
    return {};
}

} // namespace

void forgetInstalled(OpEnv &env, const QString &path)
{
    const std::string p = path.toStdString();
    std::erase_if(env.installLog, [&](const InstallLogEntry &e) { return e.target == p || e.target.starts_with(p + '/'); });
}

bool removePathJournaled(OpEnv &env, const QString &op, const QString &path, QString *err, OpOutcome *crash)
{
    const QFileInfo fi(path);
    if (!fsu::existsAny(path)) return true;
    Undo::List undoActions;
    if (fi.isSymLink()) {
        undoActions.push_back(Undo::restoreSymlink(path.toStdString(), (fsu::readLink(path)).toStdString()));
    } else if (fi.isFile()) {
        const QString backup = QtText::fromStd(env.journal.newBackupPath(fi.fileName().toStdString()));
        if (!fsu::copyFileDurable(path, backup, err)) return false;
        undoActions.push_back(Undo::restoreFile(path.toStdString(), backup.toStdString(), fsu::toMode(fi.permissions())));
    } else {
        if (err) *err = QStringLiteral("%1 is not a file").arg(path);
        return false;
    }
    const bool plainFile = fi.isFile() && !fi.isSymLink();
    const bool busy = plainFile && env.isBusy(path);
    const QString aside = busy ? OpEnv::asideName(path) : QString();
    if (busy) undoActions.push_back(Undo::removeFile(aside.toStdString()));
    if (!env.record(op, {path}, undoActions)) { *crash = env.abortOutcome(); return false; }
    if (busy) {
        if (!QFile::rename(path, aside)) { if (err) *err = QStringLiteral("cannot move locked file %1 aside").arg(path); return false; }
        env.done();
        forgetInstalled(env, path);
        env.deferCleanup(aside);
        return true;
    }
    if (!QFile::remove(path)) {
        // Windows: a running executable cannot be deleted but can be renamed; park it and delete it later.
        const QString parked = plainFile ? OpEnv::asideName(path) : QString();
        if (parked.isEmpty() || !QFile::rename(path, parked)) {
            if (err) *err = QStringLiteral("cannot remove %1").arg(path);
            return false;
        }
        env.done();
        forgetInstalled(env, path);
        env.deferCleanup(parked);
        return true;
    }
    env.done();
    forgetInstalled(env, path);
    return true;
}

bool removeEmptyDirJournaled(OpEnv &env, const QString &path, bool *nonEmpty, QString *err, OpOutcome *crash)
{
    *nonEmpty = false;
    const QFileInfo fi(path);
    if (!fi.isDir() || fi.isSymLink()) return true;
    if (!QDir(path).isEmpty(QDir::AllEntries | QDir::NoDotAndDotDot | QDir::Hidden | QDir::System)) {
        *nonEmpty = true;
        return true;
    }
    if (!env.record(QStringLiteral("RMDir"), {path}, Undo::List{Undo::makeDir(path.toStdString(), fsu::toMode(fi.permissions()))})) {
        *crash = env.abortOutcome();
        return false;
    }
    if (!QDir().rmdir(path)) {
        if (err) *err = QStringLiteral("cannot remove directory %1").arg(path);
        return false;
    }
    env.done();
    return true;
}

void registerFileOps(OpRegistry &m)
{
    m.add(QStringLiteral("setoutpath"), opSetOutPath);
    m.add(QStringLiteral("delete"), opDelete);
    m.add(QStringLiteral("rmdir"), opRMDir);
    m.add(QStringLiteral("rename"), opRename);
    m.add(QStringLiteral("copyfiles"), opCopyFiles);
    m.add(QStringLiteral("createdirectory"), opCreateDirectory);
    m.add(QStringLiteral("chmod"), opChmod);
    m.add(QStringLiteral("symlink"), opSymlink);
    // File needs the instruction's data array, which the engine passes through OpArgs::data.
    m.add(QStringLiteral("file"), [](OpEnv &env, const OpArgs &a) {
        Instr in;
        in.data = a.data;
        return opFile(env, a, in);
    });
}

} // namespace updraft::uds
