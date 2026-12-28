#include "AppInstaller.h"

#include "CodeSign.h"

#include "MacOSXComputer.h"
#include "SitWriter.h"
#include "Tree.h"
#include "updraft/legacy/Payload.h"

#include <cstdio>

#include <sys/stat.h>
#include <unistd.h>
#include "updraft/legacy/Progress.h"

namespace updraft::macosx
{

using legacy::RunResult;

AppInstaller::AppInstaller(MacOSXHost& host, const legacy::RunRequest& request)
    : m_host(host),
      m_request(request),
      m_area(request.folder + "/unpacked"),
      m_image(request.folder + "/image"),
      m_replaced(request.folder + "/replaced"),
      m_applications(request.applications.empty() ? "/Applications" : request.applications)
{}

RunResult AppInstaller::install()
{
    if (!leaveImage() || !Tree::remove(m_area) || mkdir(m_area.c_str(), 0700) != 0)
    {
        return failed("Cannot clear " + m_area);
    }

    const RunResult result = legacy::Paths::extension(m_request.file) == ".sit" ? fromArchive() : fromImage();

    Tree::remove(m_area);
    return result;
}

RunResult AppInstaller::fromArchive()
{
    const auto archive = legacy::Progress::counted(m_host, m_host.open(m_request.file, false), m_request.size);

    if (!archive)
    {
        return failed("Cannot open " + m_request.file);
    }

    SitWriter writer(m_area);
    const std::string why = legacy::StuffIt::unpack(*archive, writer, {});

    return why.empty() ? choose(m_area, true) : failed(why);
}

RunResult AppInstaller::fromImage()
{
    if (mkdir(m_image.c_str(), 0700) != 0)
    {
        return failed("Cannot create " + m_image);
    }

    // It reads an answer about a licence from its input, where it finds nothing: nobody is asked, so nothing is agreed
    // to.
    const RunResult opened = start(
    {
        "/usr/bin/hdiutil", "attach", "-readonly", "-nobrowse", "-noautoopen", "-mountpoint", m_image, m_request.file
    });
    const RunResult result = well(opened) ? choose(m_image, false)
                             : opened.end == RunResult::End::Exited
                                 ? failed("The disk image cannot be opened, or it asks to agree to a licence")
                                 : opened;

    leaveImage();
    return result;
}

RunResult AppInstaller::choose(const std::string& folder, bool copied)
{
    std::string why;
    const std::vector<legacy::Payload::Item> items = Tree::list(folder);
    const legacy::Payload::Item* item = legacy::Payload::pick(items, &why);

    if (!item)
    {
        return failed(why);
    }

    const std::string from = folder + "/" + item->name;

    if (item->kind == legacy::Payload::Kind::Package && !(why = signedBy(*item, from)).empty())
    {
        return failed(why);
    }

    if (item->kind == legacy::Payload::Kind::Package)
    {
        return start(MacOSXHost::packageLine(from));
    }

    if (!copied)
    {
        const RunResult copy = start({ "/usr/bin/ditto", "--rsrc", from, m_area + "/" + item->name });
        if (!well(copy))
        {
            return copy.end == RunResult::End::Exited ? failed("Cannot copy " + item->name + " (is the disk full?)")
                                                      : copy;
        }
    }

    why = signedBy(*item, m_area + "/" + item->name);

    if (why.empty())
    {
        why = place(item->name);
    }

    return why.empty() ? RunResult{ RunResult::End::Exited, 0, {} } : failed(why);
}

std::string AppInstaller::signedBy(const legacy::Payload::Item& item, const std::string& path) const
{
    if (!m_request.signer)
    {
        return {};
    }

    const std::string& team = m_request.signer->teamId;

    if (item.kind == legacy::Payload::Kind::Package)
    {
        return CodeSign::readsPackages() ? CodeSign::package(path, team)
                                         : "The vendor's signature cannot be checked here";
    }

    const std::vector<legacy::Payload::Item> inside = Tree::list(path);

    const bool folder = legacy::Paths::extension(item.name) != ".app";
    if (!folder)
    {
        return CodeSign::application(path, team);
    }

    std::string found;

    for (const legacy::Payload::Item& i : inside)
    {
        if (legacy::Paths::extension(i.name) != ".app")
        {
            continue;
        }

        if (const std::string why = CodeSign::application(path + "/" + i.name, team); !why.empty())
        {
            return why;
        }

        found = i.name;
    }

    return found.empty() ? "There is no application in " + item.name + " whose signature could be checked"
                         : std::string();
}

std::string AppInstaller::place(const std::string& name) const
{
    const std::string from = m_area + "/" + name;
    const std::string to = m_applications + "/" + name;
    const std::string old = m_replaced + "/" + name;

    if (!Tree::sameDisk(m_area, m_applications))
    {
        return "This client and " + m_applications + " must be on the same disk";
    }

    if (MacOSXComputer().misled(to, false))
    {
        return "Somebody else put a link on the way to " + to;
    }

    if (!Tree::tidy(from))
    {
        return "Cannot prepare " + name;
    }

    const bool replaces = Tree::exists(to);

    if (replaces && !Tree::sameApplication(to, from))
    {
        return "Something else called " + name + " is in " + m_applications;
    }

    if (replaces)
    {
        if (!Tree::remove(old) || (mkdir(m_replaced.c_str(), 0700) != 0 && !Tree::exists(m_replaced)))
        {
            return "Cannot clear " + m_replaced;
        }

        if (std::rename(to.c_str(), old.c_str()) != 0)
        {
            return "Cannot replace " + to;
        }
    }

    if (std::rename(from.c_str(), to.c_str()) == 0)
    {
        return {};
    }

    if (replaces)
    {
        std::rename(old.c_str(), to.c_str()); // as it was
    }

    return "Cannot write to " + m_applications;
}

// Also what an installation that was cut off left open. True when nothing is there any more.
bool AppInstaller::leaveImage() const
{
    if (!Tree::exists(m_image))
    {
        return true;
    }

    const auto mounted = [this]
    {
        return !Tree::sameDisk(m_image, m_request.folder);
    };

    for (int i = 0; i < 5 && mounted(); ++i)
    {
        if (i > 0)
        {
            sleep(1); // something may be looking at the new disk
        }

        start({ "/usr/bin/hdiutil", "detach", m_image });
    }

    if (mounted())
    {
        start({ "/usr/bin/hdiutil", "detach", "-force", m_image });
    }

    return !mounted() && rmdir(m_image.c_str()) == 0;
}

} // namespace updraft::macosx
