#include "BuiltinOps.h"
#include "Paths.h"
#include "Placer.h"
#include "StepBytes.h"
#include "updraft/base/Fs.h"
#include "updraft/base/Text.h"
#include "updraft/uds/Files.h"
#include "updraft/uds/OpApi.h"
#include "updraft/uds/SystemFolders.h"
#include "updraft/uds/Undo.h"

#include <algorithm>
#include <cmath>
#include <filesystem>

namespace updraft::uds
{

namespace fs = std::filesystem;
using base::Fs;
using base::Text;

namespace
{

bool stop(const OpOutcome& o)
{
    return !o.ok || o.crash;
}

// Creates the directory chain for `dir` with undo records; each created level is logged for the uninstaller.
OpOutcome makeDirs(OpEnv& env, const std::string& op, const std::string& dir)
{
    const std::vector<std::string> missing = Files::missingDirs(dir);
    Undo::List undo;

    for (const std::string& d : missing)
    {
        undo.push_back(Undo::removeDir(d));
    }

    if (!env.record(op, { dir }, undo))
    {
        return env.abortOutcome();
    }

    if (!Files::makePath(dir) && !Files::isDir(dir))
    {
        return OpOutcome::fail("cannot create directory " + dir);
    }

    env.done();

    for (const std::string& d : missing)
    {
        env.logInstall("dir", d);
    }

    if (missing.empty() && Paths::insideInstDir(env, dir))
    {
        env.logInstall("dir", dir);
    }

    return {};
}

OpOutcome placeFile(OpEnv& env, const std::string& op, const std::string& src, const std::string& dest,
                    const std::string& sha, int mode, StepBytes* meter = nullptr)
{
    return Placer(env, op, src, dest, sha, mode, meter).run();
}

OpOutcome opSetOutPath(OpEnv& env, const OpArgs& a)
{
    const std::string path = env.path(a.a[0]);
    OpOutcome outcome = makeDirs(env, "SetOutPath", path);

    if (stop(outcome))
    {
        return outcome;
    }

    env.setVar("OUTDIR", path);
    return outcome;
}

OpOutcome fileEntry(OpEnv& env, const std::string& payload, const std::string& outDir, const base::Json& e,
                    StepBytes& meter, std::string* last)
{
    if (e.contains("dir"))
    {
        return makeDirs(env, "File", Fs::cleanPath(outDir + '/' + e["dir"].asString()));
    }

    const std::string& rel = e["src"].asString();
    const std::string src = Fs::cleanPath(payload + '/' + rel);

    // The compiler already rejects traversal; re-check at run time because the IR is just a file.
    if (!Paths::safeRelative(rel))
    {
        return OpOutcome::fail("File source '" + rel + "' is not a relative payload path");
    }

    if (Files::isLink(src) || !Files::isFile(src) || !Files::isInside(src, payload))
    {
        return OpOutcome::fail("File source '" + rel + "' is missing or outside the payload");
    }

    const std::string dest = Fs::cleanPath(outDir + '/' + e["dest"].asString());
    const OpOutcome outcome =
        placeFile(env, "File", src, dest, e["sha256"].asString(), Paths::jsonInt(e["mode"], -1), &meter);

    if (!stop(outcome))
    {
        *last = Files::fileName(dest);
    }

    return outcome;
}

OpOutcome opFile(OpEnv& env, const base::Json::Array& entries)
{
    const std::string payload = env.payloadDir();

    if (payload.empty())
    {
        return OpOutcome::fail("File needs a payload directory (none given)");
    }

    const std::string outDir = env.outDir().empty() ? env.var("INSTDIR") : env.outDir();

    StepBytes meter
    {
        env
    };

    for (const base::Json& v : entries)
    {
        const std::string& rel = v["src"].asString();
        if (!rel.empty())
        {
            meter.total += std::max<std::int64_t>(0, Paths::sizeOf(payload + '/' + rel));
        }
    }

    std::string last;

    for (const base::Json& e : entries)
    {
        const OpOutcome outcome = fileEntry(env, payload, outDir, e, meter, &last);
        if (stop(outcome))
        {
            return outcome;
        }
    }

    meter.finish(last);
    return {};
}

OpOutcome opDelete(OpEnv& env, const OpArgs& a)
{
    OpOutcome crash;
    std::string err;
    const std::string path = env.path(a.a[0]);

    if (Files::isDir(path) && !Files::isLink(path))
    {
        return OpOutcome::fail(path + " is a directory (use RMDir)");
    }

    if (!removePathJournaled(env, "Delete", path, &err, &crash))
    {
        return crash.crash || !crash.ok ? crash : OpOutcome::fail(err);
    }

    return {};
}

OpOutcome removeEmpty(OpEnv& env, const std::string& p)
{
    bool nonEmpty = false;

    OpOutcome crash;
    std::string err;
    if (!removeEmptyDirJournaled(env, p, &nonEmpty, &err, &crash))
    {
        return !crash.ok ? crash : OpOutcome::fail(err);
    }

    if (nonEmpty)
    {
        return OpOutcome::fail("directory " + p + " is not empty (use /r)");
    }

    return {};
}

OpOutcome opRMDir(OpEnv& env, const OpArgs& a)
{
    const std::string path = env.path(a.a[0]);
    const bool link = Files::isLink(path);

    if (!Files::exists(path) && !link)
    {
        return {};
    }

    if (!Files::isDir(path) || link)
    {
        return OpOutcome::fail(path + " is not a directory");
    }

    if (!a.flag("r"))
    {
        return removeEmpty(env, path);
    }

    if (Paths::isDangerousRoot(env, path))
    {
        return OpOutcome::fail("refusing to recursively remove " + path);
    }

    if (const std::string why = env.packaged().folderRefusal(path); !why.empty())
    {
        return OpOutcome::fail(why);
    }

    const std::string backup = env.journal.newBackupPath(Files::fileName(path));

    if (!env.record("RMDir", { path }, Undo::List
    {
        Undo::restoreMove(backup, path)
    }))
    {
        return env.abortOutcome();
    }

    std::string err;
    if (!Files::moveTree(path, backup, &err))
    {
        return OpOutcome::fail(err);
    }

    env.done();
    forgetInstalled(env, path);
    return {};
}

std::string moveRefusal(OpEnv& env, const std::string& from, const std::string& to)
{
    const bool folder = Files::isDir(from) && !Files::isLink(from);
    const std::string why =
        folder ? env.packaged().folderRefusal(from) : env.packaged().refusal(from, PackagedFiles::Change::Remove);

    return why.empty() ? env.packaged().refusal(to, PackagedFiles::Change::Edit) : why;
}

OpOutcome opRename(OpEnv& env, const OpArgs& a)
{
    const std::string from = env.path(a.a[0]);
    const std::string to = env.path(a.a[1]);
    std::string err;

    if (Paths::isDangerousRoot(env, from))
    {
        return OpOutcome::fail("refusing to move " + from);
    }

    if (!Files::existsAny(from))
    {
        return OpOutcome::fail(from + " does not exist");
    }

    if (Files::existsAny(to))
    {
        return OpOutcome::fail("rename target " + to + " already exists");
    }

    if (const std::string why = moveRefusal(env, from, to); !why.empty())
    {
        return OpOutcome::fail(why);
    }

    Undo::List undo;
    std::vector<std::string> created;

    env.addDirUndo(Paths::absoluteFolder(to), &undo, &created);
    undo.push_back(Undo::restoreMove(to, from));

    if (!env.record("Rename", { from, to }, undo))
    {
        return env.abortOutcome();
    }

    if (!Files::moveTree(from, to, &err))
    {
        return OpOutcome::fail(err);
    }

    env.done();

    for (InstallLogEntry& e : env.installLog)
    {
        if (e.target == from)
        {
            e.target = to;
        }
        else if (e.target.starts_with(from + '/'))
        {
            e.target = to + e.target.substr(from.size());
        }
    }

    return {};
}

// The entries under `src`, relative to it and in Qt's string order; fails on the first symlink.
OpOutcome listTree(const std::string& src, std::vector<std::string>* dirs, std::vector<std::string>* files)
{
    std::error_code ec;
    fs::recursive_directory_iterator it(Fs::path(src), fs::directory_options::skip_permission_denied, ec);
    for (; !ec && it != fs::recursive_directory_iterator(); it.increment(ec))
    {
        const std::string path = src + '/' + Fs::utf8(it->path().lexically_relative(Fs::path(src)));

        if (Files::isLink(path))
        {
            return OpOutcome::fail("refusing to copy symlink " + path);
        }

        (Files::isDir(path) ? dirs : files)->push_back(path.substr(src.size() + 1));
    }

    std::sort(dirs->begin(), dirs->end(), Paths::utf16Less);
    std::sort(files->begin(), files->end(), Paths::utf16Less);
    return {};
}

OpOutcome copyTree(OpEnv& env, const std::string& src, const std::string& dst)
{
    OpOutcome outcome = makeDirs(env, "CopyFiles", dst);

    if (stop(outcome))
    {
        return outcome;
    }

    std::vector<std::string> dirs;
    std::vector<std::string> files;

    if (outcome = listTree(src, &dirs, &files); !outcome.ok)
    {
        return outcome;
    }

    for (const std::string& d : dirs)
    {
        if (outcome = makeDirs(env, "CopyFiles", dst + '/' + d); stop(outcome))
        {
            return outcome;
        }
    }

    StepBytes meter
    {
        env
    };

    for (const std::string& f : files)
    {
        meter.total += Paths::sizeOf(src + '/' + f);
    }

    for (const std::string& f : files)
    {
        if (outcome = placeFile(env, "CopyFiles", src + '/' + f, dst + '/' + f, {}, Files::modeOf(src + '/' + f) & 0777,
                                &meter);
            stop(outcome))
        {
            return outcome;
        }
    }

    meter.finish(files.empty() ? std::string() : Files::fileName(files.back()));
    return {};
}

OpOutcome opCopyFiles(OpEnv& env, const OpArgs& a)
{
    const std::string src = env.path(a.a[0]);
    std::string dst = env.path(a.a[1]);

    if (!Files::exists(src))
    {
        return OpOutcome::fail(src + " does not exist");
    }

    if (Files::isLink(src))
    {
        return OpOutcome::fail("refusing to copy symlink " + src);
    }

    if (Files::isFile(src))
    {
        if (Files::isDir(dst))
        {
            dst = dst + '/' + Files::fileName(src);
        }

        return placeFile(env, "CopyFiles", src, dst, {}, Files::modeOf(src) & 0777);
    }

    if (!a.flag("r"))
    {
        return OpOutcome::fail(src + " is a directory (use /r)");
    }

    if (dst == src || dst.starts_with(src + '/'))
    {
        return OpOutcome::fail("cannot copy " + src + " into itself");
    }

    return copyTree(env, src, dst);
}

OpOutcome opCreateDirectory(OpEnv& env, const OpArgs& a)
{
    return makeDirs(env, "CreateDirectory", env.path(a.a[0]));
}

OpOutcome opChmod(OpEnv& env, const OpArgs& a)
{
    const std::string path = env.path(a.a[0]);
    std::int64_t mode = 0;

    if (!Text::toInt64(a.a[1], &mode, 8) || mode < 0 || mode > 07777)
    {
        return OpOutcome::fail("invalid octal mode '" + a.a[1] + "'");
    }

    if (!Files::exists(path))
    {
        return OpOutcome::fail(path + " does not exist");
    }

    // rights are those of what a link leads to
    std::error_code ec;
    const std::string meant = Files::isLink(path) ? Fs::utf8(fs::canonical(Fs::path(path), ec)) : path;
    if (const std::string why = env.packaged().refusal(meant, PackagedFiles::Change::Edit); !why.empty())
    {
        return OpOutcome::fail(why);
    }

    if (!env.record("Chmod", { path, a.a[1] }, Undo::List
    {
        Undo::chmod(path, Files::modeOf(path))
    }))
    {
        return env.abortOutcome();
    }

    // Only the permission bits: set-id and sticky bits were never applied.
    if (!Files::setMode(path, int(mode) & 0777))
    {
        return OpOutcome::fail("cannot change permissions of " + path);
    }

    env.done();
    return {};
}

OpOutcome opSymlink(OpEnv& env, const OpArgs& a)
{
    const std::string& target = a.a[0]; // kept exactly as written (may be relative)
    const std::string link = env.path(a.a[1]);
    std::string err;

    if (Files::existsAny(link))
    {
        if (Files::isLink(link) && Files::readLink(link) == target)
        {
            env.logInstall("symlink", link);
            return {};
        }

        return OpOutcome::fail(link + " already exists");
    }

    Undo::List undo;
    std::vector<std::string> created;

    env.addDirUndo(Paths::absoluteFolder(link), &undo, &created);
    undo.push_back(Undo::removeFile(link));

    if (!env.record("Symlink", { target, link }, undo))
    {
        return env.abortOutcome();
    }

    if (!Files::ensureParent(link, &err) || !Files::makeSymlink(target, link, &err))
    {
        return OpOutcome::fail(err);
    }

    env.done();

    for (const std::string& d : created)
    {
        env.logInstall("dir", d);
    }

    env.logInstall("symlink", link);
    return {};
}

// Undo for removing a file or link at `path`; false (with *err) for anything else.
bool removalUndo(OpEnv& env, const std::string& path, Undo::List* undo, std::string* err)
{
    if (Files::isLink(path))
    {
        undo->push_back(Undo::restoreSymlink(path, Files::readLink(path)));
        return true;
    }

    if (!Files::isFile(path))
    {
        if (err)
        {
            *err = path + " is not a file";
        }

        return false;
    }

    const std::string backup = env.journal.newBackupPath(Files::fileName(path));

    std::string why;
    if (!Files::copyFileDurable(path, backup, &why))
    {
        if (err)
        {
            *err = why;
        }

        return false;
    }

    undo->push_back(Undo::restoreFile(path, backup, Files::modeOf(path)));
    return true;
}

// Moves a file out of the way instead of deleting it; it is removed later (or after a restart).
bool parkAside(OpEnv& env, const std::string& path, const std::string& aside, std::string* err)
{
    if (!Files::rename(path, aside))
    {
        if (err)
        {
            *err = "cannot move locked file " + path + " aside";
        }

        return false;
    }

    env.done();
    forgetInstalled(env, path);
    env.deferCleanup(aside);
    return true;
}

}

void forgetInstalled(OpEnv& env, const std::string& p)
{
    const auto matches = [&](const InstallLogEntry& e)
    {
        return e.target == p || e.target.starts_with(p + '/');
    };

    std::erase_if(env.installLog, matches);
}

bool removePathJournaled(OpEnv& env, const std::string& op, const std::string& path, std::string* err, OpOutcome* crash)
{
    if (!Files::existsAny(path))
    {
        return true;
    }

    if (const std::string why = env.packaged().refusal(path, PackagedFiles::Change::Remove); !why.empty())
    {
        if (err)
        {
            *err = why;
        }

        return false;
    }

    Undo::List undo;

    if (!removalUndo(env, path, &undo, err))
    {
        return false;
    }

    const bool plainFile = Files::isFile(path) && !Files::isLink(path);
    const bool busy = plainFile && env.isBusy(path);
    const std::string aside = busy ? OpEnv::asideName(path) : std::string();

    if (busy)
    {
        undo.push_back(Undo::removeFile(aside));
    }

    if (!env.record(op, { path }, undo))
    {
        *crash = env.abortOutcome();

        return false;
    }

    if (busy)
    {
        return parkAside(env, path, aside, err);
    }

    if (!Files::removeFileOrLink(path))
    {
        // Windows: a running executable cannot be deleted but can be renamed; park it and delete it later.
        const bool parked = plainFile && parkAside(env, path, OpEnv::asideName(path), nullptr);

        if (!parked && err)
        {
            *err = "cannot remove " + path;
        }

        return parked;
    }

    env.done();
    forgetInstalled(env, path);
    return true;
}

bool removeEmptyDirJournaled(OpEnv& env, const std::string& path, bool* nonEmpty, std::string* err, OpOutcome* crash)
{
    *nonEmpty = false;

    if (!Files::isDir(path) || Files::isLink(path))
    {
        return true;
    }

    if (!Paths::isEmptyDir(path))
    {
        *nonEmpty = true;

        return true;
    }

    if (!env.record("RMDir", { path }, Undo::List
    {
        Undo::makeDir(path, Files::modeOf(path))
    }))
    {
        *crash = env.abortOutcome();

        return false;
    }

    if (!Files::removeEmptyDir(path))
    {
        if (err)
        {
            *err = "cannot remove directory " + path;
        }

        return false;
    }

    env.done();
    return true;
}

void registerFileOps(OpRegistry& m)
{
    m.add("setoutpath", opSetOutPath);
    m.add("delete", opDelete);
    m.add("rmdir", opRMDir);
    m.add("rename", opRename);
    m.add("copyfiles", opCopyFiles);
    m.add("createdirectory", opCreateDirectory);
    m.add("chmod", opChmod);
    m.add("symlink", opSymlink);

    // File needs the instruction's data array, which the engine passes through OpArgs::data.
    const auto item = [](OpEnv& env, const OpArgs& a)
    {
        return opFile(env, a.data.array());
    };

    m.add("file", item);
}

} // namespace updraft::uds
