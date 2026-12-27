#include "BuiltinOps.h"

#include "updraft/base/Fs.h"
#include "updraft/base/Progress.h"
#include "updraft/base/Text.h"
#include "updraft/uds/Files.h"
#include "updraft/uds/SystemFolders.h"
#include "updraft/uds/Undo.h"

#include <algorithm>
#include <cmath>
#include <filesystem>
#include <limits>

namespace updraft::uds
{

namespace fs = std::filesystem;
using base::Fs;
using base::Text;

namespace
{

// Byte progress across the files of one op (File with many entries, CopyFiles /r), passed to the host throttled.
struct StepBytes
{
    OpEnv& env;
    std::int64_t total = 0;
    std::int64_t done = 0;
    base::ProgressThrottle throttle{ 100 };

    void add(std::int64_t n, const std::string& item)
    {
        done += n;

        if (throttle.due())
        {
            env.stepProgress(done, total, item);
        }
    }

    void finish(const std::string& item)
    {
        if (total > 0)
        {
            env.stepProgress(total, total, item);
        }
    }
};

// The path checks and filesystem steps of the file ops, spelled as QFileInfo, QFile and QDir behaved.
class Paths
{
public:
    static std::int64_t sizeOf(const std::string& p) // of what a link points to; 0 when missing
    {
        std::error_code ec;
        const auto n = fs::file_size(Fs::path(p), ec);
        return ec ? 0 : std::int64_t(n);
    }

    static std::string absoluteFolder(const std::string& p) { return Files::folderOf(Fs::absolutePath(p)); }

    static bool isEmptyDir(const std::string& dir) // an unreadable folder lists nothing
    {
        std::error_code ec;
        fs::directory_iterator it(Fs::path(dir), ec);
        return ec || it == fs::directory_iterator();
    }

    static bool isDangerousRoot(const OpEnv& env, const std::string& p)
    {
        const std::string c = Fs::cleanPath(p);

        if (c.empty() || c == "/" || c == "." || c == env.sys.home)
        {
            return true;
        }

        const std::u16string u = Text::toUtf16(c);

        if (u.size() == 3 && u[1] == u':' && u[2] == u'/')
        {
            return true; // drive root
        }

        if (u.size() == 2 && u[1] == u':')
        {
            return true;
        }

        // what a sandbox stands in for is judged by its place in it
        const std::string inside =
            !env.sys.sysRoot.empty() && c.starts_with(env.sys.sysRoot + "/") ? c.substr(env.sys.sysRoot.size()) : c;
        if (SystemFolders::isOne(inside))
        {
            return true;
        }

        return std::count(c.begin(), c.end(), '/') < 2 && c.find(':') == std::string::npos; // "/usr", "/opt"
    }

    static bool insideInstDir(const OpEnv& env, const std::string& p)
    {
        const std::string inst = Fs::cleanPath(env.var("INSTDIR"));
        return !inst.empty() && (p == inst || p.starts_with(inst + '/'));
    }

    static bool safeRelative(const std::string& rel)
    {
        const std::u16string u = Text::toUtf16(rel);
        if (rel.empty() || rel[0] == '/' || Text::contains(rel, "\\") || (u.size() >= 2 && u[1] == u':'))
        {
            return false;
        }

        for (const std::string& part : Text::split(rel, '/'))
        {
            if (part.empty() || part == "." || part == "..")
            {
                return false;
            }
        }

        return true;
    }

    // QJsonValue::toInt(def): a whole number in int range, else def.
    static int jsonInt(const base::Json& v, int def)
    {
        if (!v.isNumber())
        {
            return def;
        }

        const double d = v.asNumber();

        if (d != std::trunc(d) || d < std::numeric_limits<int>::min() || d > std::numeric_limits<int>::max())
        {
            return def;
        }

        return int(d);
    }

    static bool utf16Less(const std::string& a, const std::string& b) { return Text::toUtf16(a) < Text::toUtf16(b); }
};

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

// One file placed on disk with full journaling. `sha` may be empty (no verification).
class Placer
{
public:
    Placer(OpEnv& env, const std::string& op, const std::string& src, const std::string& dest, const std::string& sha,
           int mode, StepBytes* meter)
        : env(env),
          op(op),
          src(src),
          dest(dest),
          sha(sha),
          mode(mode),
          meter(meter),
          item(Files::fileName(dest))
    {}

    OpOutcome run()
    {
        Undo::List undo;
        std::vector<std::string> created;
        env.addDirUndo(Paths::absoluteFolder(dest), &undo, &created);
        const bool existed = Files::existsAny(dest);

        if (!env.protectFile(dest, &undo, &err))
        {
            return OpOutcome::fail(err);
        }

        // A locked file (a running executable) cannot be overwritten, but it can be renamed: move the old one aside,
        // write the new one, and leave the old one to be deleted once nothing holds it (or after a restart).
        if (existed && plainFile() && env.isBusy(dest))
        {
            aside = OpEnv::asideName(dest);
            undo.push_back(Undo::removeFile(aside));
        }

        if (!env.record(op, { dest }, undo))
        {
            return env.abortOutcome();
        }

        if (!aside.empty() && !Files::rename(dest, aside))
        {
            return OpOutcome::fail("cannot move locked file " + dest + " aside");
        }

        if (!install() && !retryAside(existed))
        {
            return OpOutcome::fail(err);
        }

        env.done();

        if (!aside.empty())
        {
            env.deferCleanup(aside);
        }

        for (const std::string& d : created)
        {
            env.logInstall("dir", d);
        }

        env.logInstall("file", dest, sha);
        return {};
    }

private:
    bool plainFile() const { return Files::isFile(dest) && !Files::isLink(dest); }

    bool install()
    {
        const auto onChunk = [this](std::int64_t n)
        {
            written += n;

            if (meter)
            {
                meter->add(n, item);
            }
        };

        return Files::installFile(src, dest, sha, mode, &err, onChunk);
    }

    // Real locks: the direct replace failed although the file exists; retry through the rename route.
    bool retryAside(bool existed)
    {
        if (!aside.empty() || !existed || !Files::isFile(dest) || Text::contains(err, "checksum"))
        {
            return false;
        }

        aside = OpEnv::asideName(dest);

        if (!Files::rename(dest, aside))
        {
            aside.clear();
            return false;
        }

        err.clear();

        if (meter)
        {
            meter->done -= written; // the retry writes it all again
        }

        written = 0;

        if (install())
        {
            return true;
        }

        Files::rename(aside, dest);
        return false;
    }

    OpEnv& env;
    const std::string &op, &src, &dest, &sha;
    const int mode;
    StepBytes* meter;
    const std::string item;
    std::string err, aside;
    std::int64_t written = 0;
};

OpOutcome placeFile(OpEnv& env, const std::string& op, const std::string& src, const std::string& dest,
                    const std::string& sha, int mode, StepBytes* meter = nullptr)
{
    return Placer(env, op, src, dest, sha, mode, meter).run();
}

OpOutcome opSetOutPath(OpEnv& env, const OpArgs& a)
{
    const std::string p = env.path(a.a[0]);
    OpOutcome o = makeDirs(env, "SetOutPath", p);

    if (stop(o))
    {
        return o;
    }

    env.setVar("OUTDIR", p);
    return o;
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
    const OpOutcome o =
        placeFile(env, "File", src, dest, e["sha256"].asString(), Paths::jsonInt(e["mode"], -1), &meter);

    if (!stop(o))
    {
        *last = Files::fileName(dest);
    }

    return o;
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
        const OpOutcome o = fileEntry(env, payload, outDir, e, meter, &last);
        if (stop(o))
        {
            return o;
        }
    }

    meter.finish(last);
    return {};
}

OpOutcome opDelete(OpEnv& env, const OpArgs& a)
{
    OpOutcome crash;
    std::string err;
    const std::string p = env.path(a.a[0]);

    if (Files::isDir(p) && !Files::isLink(p))
    {
        return OpOutcome::fail(p + " is a directory (use RMDir)");
    }

    if (!removePathJournaled(env, "Delete", p, &err, &crash))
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
    const std::string p = env.path(a.a[0]);
    const bool link = Files::isLink(p);

    if (!Files::exists(p) && !link)
    {
        return {};
    }

    if (!Files::isDir(p) || link)
    {
        return OpOutcome::fail(p + " is not a directory");
    }

    if (!a.flag("r"))
    {
        return removeEmpty(env, p);
    }

    if (Paths::isDangerousRoot(env, p))
    {
        return OpOutcome::fail("refusing to recursively remove " + p);
    }

    const std::string backup = env.journal.newBackupPath(Files::fileName(p));

    if (!env.record("RMDir", { p }, Undo::List
    {
        Undo::restoreMove(backup, p)
    }))
    {
        return env.abortOutcome();
    }

    std::string err;
    if (!Files::moveTree(p, backup, &err))
    {
        return OpOutcome::fail(err);
    }

    env.done();
    forgetInstalled(env, p);
    return {};
}

OpOutcome opRename(OpEnv& env, const OpArgs& a)
{
    const std::string from = env.path(a.a[0]), to = env.path(a.a[1]);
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
    OpOutcome o = makeDirs(env, "CopyFiles", dst);

    if (stop(o))
    {
        return o;
    }

    std::vector<std::string> dirs, files;

    if (o = listTree(src, &dirs, &files); !o.ok)
    {
        return o;
    }

    for (const std::string& d : dirs)
    {
        if (o = makeDirs(env, "CopyFiles", dst + '/' + d); stop(o))
        {
            return o;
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
        if (o = placeFile(env, "CopyFiles", src + '/' + f, dst + '/' + f, {}, Files::modeOf(src + '/' + f) & 0777,
                          &meter);
            stop(o))
        {
            return o;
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
    const std::string p = env.path(a.a[0]);
    std::int64_t mode = 0;

    if (!Text::toInt64(a.a[1], &mode, 8) || mode < 0 || mode > 07777)
    {
        return OpOutcome::fail("invalid octal mode '" + a.a[1] + "'");
    }

    if (!Files::exists(p))
    {
        return OpOutcome::fail(p + " does not exist");
    }

    if (!env.record("Chmod", { p, a.a[1] }, Undo::List
    {
        Undo::chmod(p, Files::modeOf(p))
    }))
    {
        return env.abortOutcome();
    }

    // Only the permission bits: set-id and sticky bits were never applied.
    if (!Files::setMode(p, int(mode) & 0777))
    {
        return OpOutcome::fail("cannot change permissions of " + p);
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

} // namespace

void forgetInstalled(OpEnv& env, const std::string& p)
{
    std::erase_if(env.installLog,
                  [&](const InstallLogEntry& e)
                  {
                      return e.target == p || e.target.starts_with(p + '/');
                  });
}

bool removePathJournaled(OpEnv& env, const std::string& op, const std::string& path, std::string* err, OpOutcome* crash)
{
    if (!Files::existsAny(path))
    {
        return true;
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
        if (!plainFile || !parkAside(env, path, OpEnv::asideName(path), nullptr))
        {
            if (err)
            {
                *err = "cannot remove " + path;
            }

            return false;
        }

        return true;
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
    m.add("file",
          [](OpEnv& env, const OpArgs& a)
          {
              return opFile(env, a.data.array());
          });
}

} // namespace updraft::uds
