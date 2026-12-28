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
    KindTable& table = KindTable::get();
    const std::lock_guard guard(table.lock);
    table.handlers[kind] = std::move(handler);
}

std::string Undo::apply(const Action& action)
{
    const std::string text = action["k"].asString();
    Handler handler;

    {
        KindTable& table = KindTable::get();
        const std::lock_guard guard(table.lock);

        if (const auto it = table.handlers.find(text); it != table.handlers.end())
        {
            handler = it->second;
        }
    }

    if (handler)
    {
        return handler(action);
    }

    bool handled = false;
    const std::string result =
        applyPlatformUndo(action, &handled); // reg_value / reg_tree / service_remove / os_cmd / ls_default

    return handled ? result : "unknown undo action '" + text + "'";
}

} // namespace updraft::uds
