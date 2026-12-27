#include "updraft/agent/AppImage.h"

#include "updraft/agent/OpenPrograms.h"
#include "updraft/base/Fs.h"
#include "updraft/base/Text.h"
#include "updraft/base/TrustedPath.h"
#include "updraft/mac_apps/AppBundle.h"
#include "updraft/mac_apps/CodeSign.h"
#include "updraft/mac_apps/Tool.h"

#include <cerrno>
#include <cstring>
#include <filesystem>

#ifdef __APPLE__
#include <cstdio>
#include <sys/stat.h>
#include <unistd.h>
#endif

namespace updraft::agent
{

using base::Fs;
using base::Text;
using mac_apps::CodeSign;
namespace fs = std::filesystem;

AppImage::AppImage(const InstallerSpec& spec, std::string image, const ExternalInstaller::Host& host)
    : m_spec(spec),
      m_host(host),
      m_image(std::move(image)),
      m_area(host.apps.area),
      m_disk(m_area + "/image")
{}

ExternalResult AppImage::failed(std::string why)
{
    ExternalResult r;
    r.error = std::move(why);
    return r;
}

#ifndef __APPLE__

ExternalResult AppImage::install()
{
    return failed("disk images are installed on macos only");
}

ExternalResult AppImage::Placed::away() const
{
    return failed("disk images are installed on macos only");
}

bool AppImage::Placed::back() const
{
    return false;
}

void AppImage::Placed::gone() const {}

#else

ExternalResult AppImage::install()
{
    std::string why;

    if (m_area.empty() || m_host.apps.folder.empty())
    {
        return failed("no folder to put the application in");
    }

    if (!base::TrustedPath::makePrivateDir(m_area, 0700, &why))
    {
        return failed("unsafe folder: " + why);
    }

    if (!m_disk.close() || !Fs::removeTree(m_area + "/new") || !Fs::makeDirs(m_area + "/new"))
    {
        return failed("cannot clear " + m_area);
    }

    why = copyFrom(m_image);

    if (!m_disk.close())
    {
        say("the disk image could not be closed");
    }

    if (why.empty())
    {
        why = verify();
    }

    const ExternalResult r = why.empty() ? place() : failed(why);
    Fs::removeTree(m_area + "/new");
    return r;
}

std::string AppImage::copyFrom(const std::string& image)
{
    std::string why = m_disk.open(image, limits());

    if (!why.empty())
    {
        return why;
    }

    const std::vector<std::string> found = m_disk.applications(&why);

    if (!why.empty())
    {
        return why;
    }

    if (found.size() != 1)
    {
        return found.empty() ? "there is no application on the disk image"
                             : "there is more than one application on the disk image";
    }

    m_name = found.front();
    m_staged = m_area + "/new/" + m_name;
    say("Copying " + m_name);
    return mac_apps::Tool::run("/usr/bin/ditto",
                               { "--rsrc", "--noacl", "--noqtn", m_disk.folder() + "/" + m_name, m_staged },
                               "cannot copy " + m_name, limits());
}

// The copy that will be used, not what was on the image.
std::string AppImage::verify() const
{
    if (!tidy(m_staged))
    {
        return "cannot prepare " + m_name;
    }

    const auto about = [this](const std::string& why)
    {
        return why.empty() ? why : m_name + ": " + why;
    };

    if (!m_spec.signer)
    {
        say("The manifest names no vendor signer for " + m_name);
        return about(CodeSign::unchanged(m_staged));
    }

    if (m_spec.signer->teamId.empty())
    {
        return "only a Team ID can be checked on macOS; the manifest names just a subject";
    }

    const std::string why = CodeSign::byTeam(m_staged, m_spec.signer->teamId);
    return about(why.empty() ? CodeSign::notarized(m_staged) : why);
}

// Nobody but the owner may change it, nothing in it runs as somebody else, and it is root's when root installs it.
bool AppImage::tidy(const std::string& tree)
{
    constexpr gid_t kAdmin = 80;
    const auto one = [](const std::string& path)
    {
        struct stat s;

        if (lstat(path.c_str(), &s) != 0 || (!S_ISREG(s.st_mode) && !S_ISDIR(s.st_mode) && !S_ISLNK(s.st_mode)))
        {
            return false;
        }

        if (geteuid() == 0 && lchown(path.c_str(), 0, kAdmin) != 0)
        {
            return false;
        }

        return S_ISLNK(s.st_mode) || chmod(path.c_str(), (s.st_mode & 0755) | (S_ISDIR(s.st_mode) ? 0700 : 0600)) == 0;
    };

    if (!mac_apps::AppBundle::dropFinderNotes(tree) || !one(tree))
    {
        return false;
    }

    std::error_code ec;

    for (fs::recursive_directory_iterator it(Fs::path(tree), ec), end; !ec && it != end; it.increment(ec))
    {
        if (!one(Fs::utf8(it->path())))
        {
            return false;
        }
    }

    return !ec;
}

ExternalResult AppImage::place()
{
    if (m_host.cancel && m_host.cancel->load())
    {
        return failed("cancelled; nothing was changed");
    }

    const std::string to = m_host.apps.folder + "/" + m_name;

    if (!Fs::makeDirs(m_host.apps.folder))
    {
        return failed("cannot create " + m_host.apps.folder);
    }

    if (Fs::existsAny(to))
    {
        return exchange(to);
    }

    if (std::rename(m_staged.c_str(), to.c_str()) != 0)
    {
        return failed("cannot write to " + m_host.apps.folder + ": " + std::strerror(errno));
    }

    say(m_name + " is in " + m_host.apps.folder);
    ExternalResult r;
    r.application = to;
    r.identifier = identifier(to);
    r.ok = true;
    return r;
}

ExternalResult AppImage::exchange(const std::string& to)
{
    const std::string id = identifier(m_staged);
    std::error_code ec;
    if (id.empty() || fs::is_symlink(Fs::path(to), ec) || identifier(to) != id)
    {
        return failed("something else called " + m_name + " is in " + m_host.apps.folder);
    }

    ExternalResult r;
    r.inUse = to;
    r.error = m_name + " is open";

    if (OpenPrograms::under(to))
    {
        return r;
    }

    const auto swap = [&]
    {
        return renamex_np(m_staged.c_str(), to.c_str(), RENAME_SWAP) == 0;
    };

    if (!swap())
    {
        return failed("cannot replace " + to + ": " + std::strerror(errno));
    }

    if (OpenPrograms::under(m_staged) && swap())
    {
        return r; // opened at the last moment: as it was
    }

    putAside(m_staged);
    say(m_name + " was replaced in " + m_host.apps.folder);
    r = {};
    r.application = to;
    r.identifier = identifier(to);
    r.ok = true;
    return r;
}

// An application this agent did not install itself has no other way back.
void AppImage::putAside(const std::string& old) const
{
    const std::string kept = m_area + "/replaced";

    if (!m_host.apps.keepReplaced)
    {
        return; // goes with the working folder
    }

    if (Fs::removeTree(kept) && Fs::makeDirs(kept) && std::rename(old.c_str(), (kept + "/" + m_name).c_str()) == 0)
    {
        say("The one before is kept in " + kept);
    }
    else
    {
        say("The one before could not be kept");
    }
}

namespace
{

std::string nameOf(const std::string& path)
{
    return path.substr(path.find_last_of('/') + 1);
}

}

ExternalResult AppImage::Placed::away() const
{
    ExternalResult r;
    std::string why;
    std::error_code ec;

    if (!base::TrustedPath::makePrivateDir(area, 0700, &why))
    {
        return failed("unsafe folder: " + why);
    }

    const std::string kept = area + "/removed";
    const std::string there = kept + "/" + nameOf(application);

    if (!Fs::existsAny(application))
    {
        r.ok = true;
        return r;
    }

    if (identifier.empty() || fs::is_symlink(Fs::path(application), ec) ||
        AppImage::identifier(application) != identifier)
    {
        return failed(nameOf(application) + " is not the application that was installed: remove it by hand");
    }

    r.inUse = application;
    r.error = nameOf(application) + " is open; close it and try again";

    if (OpenPrograms::under(application))
    {
        return r;
    }

    if (!Fs::removeTree(kept) || !Fs::makeDirs(kept))
    {
        return failed("cannot clear " + kept);
    }

    if (std::rename(application.c_str(), there.c_str()) != 0)
    {
        return failed("cannot remove " + application + ": " + std::strerror(errno));
    }

    if (OpenPrograms::under(there) && back())
    {
        return r; // opened at the last moment: as it was
    }

    r = {};
    r.ok = true;
    return r;
}

// Never over something that has taken its place since.
bool AppImage::Placed::back() const
{
    const std::string there = area + "/removed/" + nameOf(application);
    return Fs::existsAny(there) && !Fs::existsAny(application) && std::rename(there.c_str(), application.c_str()) == 0;
}

void AppImage::Placed::gone() const
{
    Fs::removeTree(area + "/removed");
}

base::Process::Options AppImage::limits() const
{
    base::Process::Options o;
    o.timeoutMs = m_spec.timeoutMinutes * 60 * 1000;
    o.maxOutput = ExternalInstaller::kMaxCapture;
    o.cancelled = [this]
    {
        return m_host.cancel && m_host.cancel->load();
    };

    return o;
}

#endif

std::string AppImage::identifier(const std::string& app)
{
    const auto about = mac_apps::AppBundle::read(app);
    return about ? about->identifier : std::string();
}

} // namespace updraft::agent
