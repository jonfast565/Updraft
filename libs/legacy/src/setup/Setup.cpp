#include "updraft/legacy/Setup.h"

#include "Installed.h"
#include "InstallLog.h"
#include "Leftovers.h"
#include "Script.h"

#include <algorithm>
#include <iterator>

namespace updraft::legacy
{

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
    if (Computer* computer = host.computer())
    {
        d = std::make_unique<Parts>(host, *computer, folder);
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
    Script script(d->ground, d->journal, package,
                  {
                      order.mode, order.previous, d->ground.native(work), order.seconds, order.into, order.applications,
                      order.sections
                  });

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
    std::set<Installed> now = script.files().installed();

    const Leftovers old(d->ground, InstallLog::read(d->ground, log), &now);
    if (!script.files().remove(old.files, &why) || !script.files().removeFolders(old.folders, &why))
    {
        return why;
    }

    *restart = *restart || script.restart();

    if (why = script.files().store(log, InstallLog::text(order, script.folder(), now)); !why.empty())
    {
        return why;
    }

    return script.files().store(InstallLog::script(d->folder, order.product), package.removal);
}

bool Setup::has(const std::string& product) const
{
    return d && d->ground.there(InstallLog::path(d->folder, product)) &&
           d->ground.there(InstallLog::script(d->folder, product));
}

std::vector<std::string> Setup::sections(const std::string& product) const
{
    return d ? InstallLog::sections(d->ground, InstallLog::path(d->folder, product)) : std::vector<std::string>();
}

std::string Setup::remove(const Order& order, bool* restart)
{
    return removeAll({ order }, restart);
}

std::string Setup::removeAll(const std::vector<Order>& orders, bool* restart)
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

    std::vector<Order> known;

    const auto isKnown = [this](const Order& order)
    {
        return has(order.product);
    };

    std::copy_if(orders.begin(), orders.end(), std::back_inserter(known), isKnown);

    if (known.empty())
    {
        return "There is no record of what it left here";
    }

    if (!d->journal.begin(&why))
    {
        return why;
    }

    for (const Order& order : known)
    {
        if (why = takeAway(order, restart); !why.empty())
        {
            break;
        }
    }

    if (why.empty())
    {
        return {};
    }

    const std::string left = d->journal.putBack();

    return left.empty() ? why : why + ". " + left;
}

std::string Setup::takeAway(const Order& order, bool* restart)
{
    const std::string log = InstallLog::path(d->folder, order.product);
    const std::string text = InstallLog::script(d->folder, order.product);
    std::string into;
    std::string why;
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

    Script script(d->ground, d->journal, package,
                  {
                      "uninstall",
                      order.version,
                      d->ground.native(d->folder + "/work"),
                      order.seconds,
                      {},
                      order.applications,
                      {}
                  });

    if (!script.takeAway(into, items, &why) || !script.files().remove({ log, text }, &why))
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
