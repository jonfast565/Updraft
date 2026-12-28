#include "MacApplication.h"

#include "updraft/base/Fs.h"
#include "updraft/mac_apps/AppBundle.h"
#include "updraft/mac_apps/CodeSign.h"
#include "updraft/mac_apps/DiskImage.h"
#include "updraft/mac_apps/Tool.h"
#include "updraft/uds/Files.h"

namespace updraft::uds
{

using base::Fs;
using mac_apps::AppBundle;
using mac_apps::DiskImage;

std::string MacApplication::imageIn(const OpEnv& env, const std::string& name)
{
    const std::string payload = Fs::cleanPath(env.payloadDir());
    const std::string file = Fs::cleanPath(payload + "/" + name);

    return !env.payloadDir().empty() && file.starts_with(payload + "/") && Files::isFile(file) ? file : std::string();
}

std::string MacApplication::stage(OpEnv& env, const std::string& image, std::string* err)
{
    DiskImage disk(env.journal.newBackupPath("image"));
    *err = disk.open(image);
    const std::vector<std::string> found = err->empty() ? disk.applications(err) : std::vector<std::string>();
    std::string staged;

    if (err->empty() && found.size() != 1)
    {
        *err = Files::fileName(image) + " has to hold exactly one application";
    }

    if (err->empty())
    {
        // A folder of its own: the application keeps its name
        staged = env.journal.newBackupPath("new") + "/" + found.front();

        *err = mac_apps::Tool::run("/usr/bin/ditto",
                                   { "--rsrc", "--noacl", "--noqtn", disk.folder() + "/" + found.front(), staged },
                                   "cannot copy " + found.front());
    }

    disk.close();

    if (err->empty() && !AppBundle::dropFinderNotes(staged))
    {
        *err = "cannot prepare " + found.front();
    }

    if (err->empty())
    {
        *err = mac_apps::CodeSign::unchanged(staged);
    }

    return err->empty() ? staged : std::string();
}

std::string MacApplication::whyNot(const std::string& there, const std::string& identifier)
{
    const auto about = Files::isLink(there) ? std::nullopt : AppBundle::read(there);

    if (!about || about->identifier != identifier)
    {
        return "something else called " + Files::fileName(there) + " is in " + Fs::utf8(Fs::path(there).parent_path());
    }

    return AppBundle::isOpen(there) ? about->name + " is open. Quit it and try again." : std::string();
}

bool MacApplication::isPutAside(OpEnv& env, const std::string& app, OpOutcome* out)
{
    const std::string backup = env.journal.newBackupPath(Files::fileName(app));

    if (!env.record("MacApplication", { app }, Undo::List
    {
        Undo::restoreMove(backup, app)
    }))
    {
        *out = env.abortOutcome();

        return false;
    }

    if (std::string err; !Files::moveTree(app, backup, &err))
    {
        *out = OpOutcome::fail(err);

        return false;
    }

    env.done();
    return true;
}

OpOutcome MacApplication::install(OpEnv& env, const OpArgs& a)
{
    const std::string image = imageIn(env, a.arg(0));
    const std::string folder = env.path(a.arg(1));

    if (image.empty())
    {
        return OpOutcome::fail(a.arg(0) + " is not in the package");
    }

    std::string err;
    const std::string staged = stage(env, image, &err);

    if (staged.empty())
    {
        return OpOutcome::fail(err);
    }

    const std::string identifier = AppBundle::read(staged).value_or(AppBundle{}).identifier;
    const std::string app = folder + "/" + Files::fileName(staged);
    OpOutcome out;

    if (Files::existsAny(app))
    {
        if (const std::string why = whyNot(app, identifier); !why.empty())
        {
            return OpOutcome::fail(why);
        }

        if (!isPutAside(env, app, &out))
        {
            return out;
        }
    }

    Undo::List undo;
    std::vector<std::string> created;

    env.addDirUndo(folder, &undo, &created);
    undo.push_back(Undo::restoreMove(app, staged));

    if (!env.record("MacApplication", { app, identifier }, undo))
    {
        return env.abortOutcome();
    }

    if (!Files::ensureParent(app, &err) || !Files::moveTree(staged, app, &err))
    {
        return OpOutcome::fail(err);
    }

    env.done();

    for (const std::string& dir : created)
    {
        env.logInstall("dir", dir);
    }

    env.logInstall("application", app, identifier);
    env.note(Files::fileName(app) + " is in " + folder);
    return out;
}

void MacApplication::takeBack(OpEnv& env, const InstallLogEntry& entry, std::vector<std::string>& warnings, bool& crash)
{
    if (!Files::existsAny(entry.target))
    {
        return;
    }

    if (const std::string why = whyNot(entry.target, entry.meta); !why.empty())
    {
        warnings.push_back("could not remove " + entry.target + ": " + why);
        return;
    }

    if (OpOutcome out; !isPutAside(env, entry.target, &out))
    {
        crash = out.crash;

        if (!crash)
        {
            warnings.push_back("could not remove " + entry.target + ": " + out.error);
        }
    }
}

} // namespace updraft::uds
