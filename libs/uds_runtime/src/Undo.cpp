#include "updraft/uds/Undo.h"

#include "updraft/base/Fs.h"
#include "updraft/uds/Files.h"
#include "updraft/uds/Registry.h"

#include <filesystem>
#include <map>
#include <mutex>

namespace updraft::uds
{

namespace fs = std::filesystem;
using base::Fs;
using base::Json;

Undo::Action Undo::removeFile(const std::string& p)
{
    return Json().set("k", "remove_file").set("path", p);
}

Undo::Action Undo::removeDir(const std::string& p)
{
    return Json().set("k", "remove_dir").set("path", p);
}

Undo::Action Undo::restoreFile(const std::string& p, const std::string& b, int m)
{
    return Json().set("k", "restore_file").set("path", p).set("backup", b).set("mode", m);
}

Undo::Action Undo::restoreMove(const std::string& f, const std::string& t)
{
    return Json().set("k", "restore_move").set("from", f).set("to", t);
}

Undo::Action Undo::chmod(const std::string& p, int m)
{
    return Json().set("k", "chmod").set("path", p).set("mode", m);
}

Undo::Action Undo::restoreSymlink(const std::string& p, const std::string& t)
{
    return Json().set("k", "restore_symlink").set("path", p).set("target", t);
}

Undo::Action Undo::makeDir(const std::string& p, int m)
{
    return Json().set("k", "make_dir").set("path", p).set("mode", m);
}

namespace
{

// The built-in kinds; each is a step the forward op can have left half done.
class FileUndo
{
public:
    static std::string str(const Json& a, const char* key) { return a[key].asString(); }

    static int mode(const Json& a, int def) { return int(a["mode"].asInt(def)); }

    static bool isRealDir(const std::string& p)
    {
        std::error_code ec;
        return fs::is_directory(fs::symlink_status(Fs::path(p), ec));
    }

    static bool exists(const std::string& p) // follows links, as QFileInfo::exists did
    {
        std::error_code ec;
        return fs::exists(fs::status(Fs::path(p), ec));
    }

    static std::string removeFile(const Json& a)
    {
        const std::string p = str(a, "path");
        if (Files::existsAny(p) && !Files::removeFileOrLink(p) && !isRealDir(p))
        {
            return "cannot remove " + p;
        }

        return {};
    }

    static std::string removeDir(const Json& a)
    {
        const std::string p = str(a, "path");
        std::error_code ec;
        if (isRealDir(p) && fs::is_empty(Fs::path(p), ec))
        {
            Files::removeEmptyDir(p); // non-empty: leave user data
        }

        return {};
    }

    static std::string restoreFile(const Json& a)
    {
        const std::string p = str(a, "path"), b = str(a, "backup");

        // Backups are written before their journal row and deleted only after a fully successful rollback, so a
        // missing backup for an entry that is not yet "undone" means the original content is lost.
        if (!exists(b))
        {
            return "backup " + b + " is missing; the original content of " + p + " cannot be restored";
        }

        std::string err;
        if (!Files::copyFile(b, p, &err))
        {
            return err;
        }

        if (const int m = mode(a, -1); m >= 0)
        {
            Files::setMode(p, m);
        }

        return {};
    }

    static std::string restoreMove(const Json& a)
    {
        const std::string from = str(a, "from"), to = str(a, "to");
        std::string err;

        // nothing to move back: fine if the destination is intact (never ran / already undone); both gone: data lost
        if (!Files::existsAny(from))
        {
            return Files::existsAny(to) ? std::string()
                                        : "neither " + from + " nor " + to + " exists; the data cannot be restored";
        }

        if (Files::existsAny(to) && !Files::removeTree(to, &err))
        {
            return err;
        }

        return Files::moveTree(from, to, &err) ? std::string() : err;
    }

    static std::string chmod(const Json& a)
    {
        const std::string p = str(a, "path");
        if (exists(p) && !Files::setMode(p, mode(a, 0)))
        {
            return "cannot restore permissions of " + p;
        }

        return {};
    }

    static std::string restoreSymlink(const Json& a)
    {
        const std::string p = str(a, "path");
        std::string err;

        if (Files::existsAny(p))
        {
            return {};
        }

        if (!Files::ensureParent(p, &err))
        {
            return err;
        }

        return Files::makeSymlink(str(a, "target"), p, &err) ? std::string() : err;
    }

    static std::string makeDir(const Json& a)
    {
        const std::string p = str(a, "path");

        if (!exists(p))
        {
            Files::makePath(p);
        }

        if (!exists(p))
        {
            return "cannot recreate directory " + p;
        }

        if (const int m = mode(a, -1); m >= 0)
        {
            Files::setMode(p, m);
        }

        return {};
    }
};

struct KindTable
{
    std::mutex lock;
    std::map<std::string, Undo::Handler> handlers =
    {
        {
            "remove_file",
            FileUndo::removeFile
        },
        {
            "remove_dir",
            FileUndo::removeDir
        },
        {
            "restore_file",
            FileUndo::restoreFile
        },
        {
            "restore_move",
            FileUndo::restoreMove
        },
        {
            "chmod",
            FileUndo::chmod
        },
        {
            "restore_symlink",
            FileUndo::restoreSymlink
        },
        {
            "make_dir",
            FileUndo::makeDir
        },
    };

    static KindTable& get()
    {
        static KindTable r;
        return r;
    }
};

} // namespace

void Undo::registerKind(const std::string& kind, Handler handler)
{
    KindTable& r = KindTable::get();
    const std::lock_guard g(r.lock);
    r.handlers[kind] = std::move(handler);
}

std::string Undo::apply(const Action& action)
{
    const std::string k = action["k"].asString();
    Handler h;

    {
        KindTable& r = KindTable::get();
        const std::lock_guard g(r.lock);

        if (const auto it = r.handlers.find(k); it != r.handlers.end())
        {
            h = it->second;
        }
    }

    if (h)
    {
        return h(action);
    }

    bool handled = false;
    const std::string r =
        applyPlatformUndo(action, &handled); // reg_value / reg_tree / service_remove / os_cmd / ls_default
    return handled ? r : "unknown undo action '" + k + "'";
}

} // namespace updraft::uds
