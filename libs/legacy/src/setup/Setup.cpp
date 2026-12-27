#include "updraft/legacy/Setup.h"

#include "Script.h"

#include "updraft/base/Crypto.h"

#include <algorithm>

namespace updraft::legacy
{

using base::Json;

namespace
{

// What a product left on this computer, in a file of its own.
class InstallLog
{
public:
    static std::string path(const std::string& folder, const std::string& product)
    {
        return folder + "/inst/" + base::Crypto::sha256Hex(product).substr(0, 8) + ".jsn";
    }

    static std::string script(const std::string& folder, const std::string& product)
    {
        return folder + "/inst/" + base::Crypto::sha256Hex(product).substr(0, 8) + ".uds";
    }

    static std::set<Installed> read(const Ground& ground, const std::string& path, std::string* into = nullptr)
    {
        std::set<Installed> out;
        std::string why;
        const auto text = ground.there(path) ? ground.read(path, &why) : std::nullopt;
        const auto doc = text ? Json::parse(*text) : std::nullopt;

        if (doc)
        {
            for (const Json& i : (*doc)["items"].array())
            {
                out.insert({ i[0].asString(), i[1].asString(), i[2].asString() });
            }
        }

        if (doc && into)
        {
            *into = (*doc)["folder"].asString();
        }

        return out;
    }

    static std::string text(const Setup::Order& order, const std::string& into, const std::set<Installed>& items)
    {
        Json::Array all;

        for (const Installed& i : items)
        {
            all.push_back(Json(Json::Array{ i.kind, i.target, i.meta }));
        }

        return Json()
            .set("format", 1)
            .set("product", order.product)
            .set("version", order.version)
            .set("folder", into)
            .set("items", Json(std::move(all)))
            .dump();
    }
};

// The version before had files this one has not. Only what came from a package and was not changed since goes: anything else may
// be somebody's work.
class Leftovers
{
public:
    Leftovers(const Ground& ground, const std::set<Installed>& before, std::set<Installed>* now)
    {
        std::set<std::string> kept;

        for (const Installed& i : *now)
        {
            kept.insert(i.target);
        }

        for (const Installed& i : before)
        {
            if (kept.count(i.target) && i.kind != "reg")
            {
                continue;
            }

            if (i.kind == "link" || (i.kind == "file" && !i.meta.empty() && ground.sha256(i.target) == i.meta))
            {
                files.push_back(i.target);
            }
            else if (i.kind == "dir")
            {
                folders.push_back(i.target);
            }
            else
            {
                now->insert(i);
            }
        }
    }

    std::vector<std::string> files, folders;
};

} // namespace

struct Setup::Parts
{
    Parts(Host& host, Computer& computer, const std::string& folder)
        : ground(host, computer),
          folder(ground.script(folder)),
          journal(ground, this->folder + "/undo")
    {}

    Ground ground;
    std::string folder;
    Journal journal;

    std::string files() const { return folder + "/work/files"; }

    void clearFiles()
    {
        const auto names = ground.kind(files()) == Ground::Kind::Folder ? ground.list(files()) : std::nullopt;

        if (!names)
        {
            return;
        }

        for (const std::string& n : *names)
        {
            ground.remove(files() + "/" + n);
        }

        ground.removeFolder(files());
    }
};

Setup::Setup(Host& host, std::string folder)
{
    if (Computer* c = host.computer())
    {
        d = std::make_unique<Parts>(host, *c, folder);
    }
}

Setup::~Setup() = default;

std::string Setup::install(const std::string& file, const Order& order, bool* restart)
{
    if (!d)
    {
        return "Updraft packages cannot be installed on this system";
    }

    std::string why;

    if (recover(&why); !why.empty())
    {
        return why;
    }

    if (!d->journal.begin(&why))
    {
        return why;
    }

    why = carryOut(file, order, restart);
    d->clearFiles();

    if (why.empty())
    {
        return {};
    }

    const std::string left = d->journal.putBack();
    return left.empty() ? why : why + ". " + left;
}

std::string Setup::carryOut(const std::string& file, const Order& order, bool* restart)
{
    d->clearFiles();
    PackageFile package;

    if (const std::string why = package.unpack(d->ground, file, d->files(), order.size); !why.empty())
    {
        return why;
    }

    if (package.product != order.product || package.version != order.version)
    {
        return "The package holds " + package.product + " " + package.version;
    }

    if (package.platform != d->ground.host.platform())
    {
        return "The package was made for " + package.platform;
    }

    const std::string work = d->folder + "/work";
    Script script(
        d->ground, d->journal, package,
        { order.mode, order.previous, d->ground.native(work), order.seconds, order.into, order.applications });

    if (const std::string why = script.refusal(); !why.empty())
    {
        return why;
    }

    std::string why;

    if (!script.run(&why))
    {
        return why;
    }

    if (order.rehearsal)
    {
        return {};
    }

    const std::string log = InstallLog::path(d->folder, order.product);
    std::set<Installed> now = script.installed();

    const Leftovers old(d->ground, InstallLog::read(d->ground, log), &now);
    if (!script.remove(old.files, &why) || !script.removeFolders(old.folders, &why))
    {
        return why;
    }

    *restart = *restart || script.restart();

    if (why = script.store(log, InstallLog::text(order, script.folder(), now)); !why.empty())
    {
        return why;
    }

    return script.store(InstallLog::script(d->folder, order.product), package.removal);
}

bool Setup::has(const std::string& product) const
{
    return d && d->ground.there(InstallLog::path(d->folder, product)) &&
           d->ground.there(InstallLog::script(d->folder, product));
}

std::string Setup::remove(const Order& order, bool* restart)
{
    if (!d)
    {
        return "Updraft packages cannot be installed on this system";
    }

    std::string why;

    if (recover(&why); !why.empty())
    {
        return why;
    }

    if (!has(order.product))
    {
        return "There is no record of what it left here";
    }

    if (!d->journal.begin(&why))
    {
        return why;
    }

    why = takeAway(order, restart);

    if (why.empty())
    {
        return {};
    }

    const std::string left = d->journal.putBack();
    return left.empty() ? why : why + ". " + left;
}

std::string Setup::takeAway(const Order& order, bool* restart)
{
    const std::string log = InstallLog::path(d->folder, order.product),
                      text = InstallLog::script(d->folder, order.product);
    std::string into, why;
    const std::set<Installed> items = InstallLog::read(d->ground, log, &into);
    const auto program = d->ground.read(text, &why);
    PackageFile package;

    if (program)
    {
        package.program = uds::Program::parse(*program, &why);
    }

    if (!package.program)
    {
        return "Its record cannot be read: " + why;
    }

    if (items.empty() || into.empty())
    {
        return "Its record cannot be read";
    }

    Script script(
        d->ground, d->journal, package,
        { "uninstall", order.version, d->ground.native(d->folder + "/work"), order.seconds, {}, order.applications });

    if (!script.takeAway(into, items, &why) || !script.remove({ log, text }, &why))
    {
        return why;
    }

    *restart = *restart || script.restart();
    return {};
}

std::string Setup::keep()
{
    std::string why;
    return !d || d->journal.keep(&why) ? std::string() : why;
}

std::string Setup::putBack()
{
    return d ? d->journal.putBack() : std::string();
}

bool Setup::recover(std::string* trouble)
{
    return d && d->journal.recover(trouble);
}

} // namespace updraft::legacy
