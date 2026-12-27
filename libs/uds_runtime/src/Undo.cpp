#include "updraft/uds/Undo.h"

#include "KindTable.h"
#include "updraft/uds/Files.h"
#include "updraft/uds/Registry.h"

#include <mutex>

namespace updraft::uds
{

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
