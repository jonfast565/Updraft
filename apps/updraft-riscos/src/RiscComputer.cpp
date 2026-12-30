#include "RiscComputer.h"

#include "RiscSystem.h"
#include "updraft/base/PathBuilder.h"
#include "updraft/legacy/RiscOsFileType.h"

#include <cstdio>
#include <kernel.h>
#include <swis.h>

namespace updraft::riscos
{

using legacy::RiscOsFileType;

bool RiscComputer::removeFolder(const std::string& path)
{
    const auto inside = RiscFile::list(path);

    return inside && inside->empty() && RiscFile::remove(path);
}

std::optional<std::vector<std::string>> RiscComputer::list(const std::string& folder) const
{
    const auto entries = RiscFile::list(folder);

    if (!entries)
    {
        return std::nullopt;
    }

    std::vector<std::string> out;

    for (const RiscFile::Entry& e : *entries)
    {
        out.push_back(base::PathBuilder::of(base::PathStyle::RiscOs).nameOf(e.name));
    }

    return out;
}

const std::string& RiscComputer::home()
{
    static const std::string found = RiscFile::real("<Boot$Dir>.^");

    return found;
}

std::map<std::string, std::string> RiscComputer::places(bool) const
{
    const std::string apps = home() + ".Apps";
    const std::string choices = RiscFile::real("<Choices$Write>");
    const std::string scrap = RiscFile::real("<Wimp$ScrapDir>");

    std::map<std::string, std::string> out =
    {
        {
            "PROGRAMFILES",
            apps
        },
        {
            "PROGRAMFILES64",
            apps
        },
        {
            "APPDIR",
            apps
        },
        {
            "HOME",
            home()
        },
        {
            "DESKTOP",
            home()
        }
    };

    for (const char* name : { "APPDATA", "LOCALAPPDATA", "PROGRAMDATA" })
    {
        if (!choices.empty())
        {
            out[name] = choices;
        }
    }

    if (!scrap.empty())
    {
        out["TEMP"] = scrap;
    }

    return out;
}

std::string RiscComputer::systemVersion() const
{
    return RiscSystem::version();
}

std::optional<std::string> RiscComputer::variable(const std::string& name) const
{
    const std::string found = RiscSystem::variable(name);

    return found.empty() ? std::nullopt : std::optional(found);
}

void RiscComputer::wait(int ms)
{
    const std::uint32_t end = RiscSystem::ticks() + std::uint32_t(ms) / 10;
    while (std::int32_t(end - RiscSystem::ticks()) > 0)
    {
        _swix(OS_UpCall, 0); // the time passes by itself
    }
}

// Remembered, because the file goes on under the name it has where it was unpacked.
std::string RiscComputer::nameFor(const std::string& file, const std::string& name) const
{
    m_types[file] = RiscOsFileType::of(name);
    return RiscOsFileType::plain(name);
}

std::optional<bool> RiscComputer::copy(const std::string& from, const std::string& to, bool fromPackage)
{
    if (!RiscFile::copy(from, to))
    {
        return false;
    }

    if (!fromPackage)
    {
        return true;
    }

    const auto known = m_types.find(from);
    const std::string name = base::PathBuilder::of(base::PathStyle::RiscOs).nameOf(to);

    return RiscFile::setType(to, known == m_types.end() ? RiscOsFileType::of(name) : known->second);
}

std::optional<std::string> RiscComputer::packManFile(const std::string& name)
{
    constexpr std::size_t kMost = 4 * 1024 * 1024;
    std::FILE* in = std::fopen(RiscFile::real("<Packages$Dir>." + name).c_str(), "rb");

    if (!in)
    {
        return std::nullopt;
    }

    std::string out;

    char part[4096];
    for (std::size_t n; out.size() <= kMost && (n = std::fread(part, 1, sizeof part, in)) > 0;)
    {
        out.append(part, n);
    }

    const bool good = !std::ferror(in) && out.size() <= kMost;

    std::fclose(in);
    return good ? std::optional(out) : std::nullopt;
}

std::string RiscComputer::keeper(const std::string& path) const
{
    constexpr std::uint32_t kFresh = 30 * 100; // PackMan may have been at work since

    if (RiscSystem::variable("Packages$Dir").empty())
    {
        return {}; // this computer has no PackMan
    }

    if (!m_packMan || RiscSystem::ticks() - m_asked > kFresh)
    {
        m_packMan.emplace();
        m_packMan->load({ &RiscComputer::packManFile, &RiscFile::real });
        m_asked = RiscSystem::ticks();
    }

    const std::string real = RiscFile::real(path);

    return m_packMan->refusal(real.empty() ? path : real);
}

std::string RiscComputer::lacks(std::string_view command) const
{
    if (command == "Symlink" || command == "Chmod")
    {
        return "RISC OS has neither links nor such permissions";
    }

    if (command.find("Reg") != std::string_view::npos && command != "RebootRequired")
    {
        return "RISC OS has no registry";
    }

    return {};
}

} // namespace updraft::riscos
