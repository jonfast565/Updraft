#include "updraft/uds/PackagedFiles.h"

#include "updraft/base/Fs.h"
#include "updraft/base/Platform.h"
#include "updraft/base/Process.h"
#include "updraft/base/Text.h"
#include "updraft/uds/Files.h"

#include <algorithm>
#include <filesystem>
#include <iterator>

namespace updraft::uds
{

namespace fs = std::filesystem;
using base::Fs;
using base::Text;

PackagedFiles PackagedFiles::ofThisSystem()
{
    Where where;

    if (const std::string home = base::Platform::homeDir();
        base::Platform::osName(base::Platform::currentOs()) == "haiku" && !home.empty())
    {
        where.haikuHome = home;
    }

    return { base::Platform::osName(base::Platform::currentOs()), std::move(where) };
}

PackagedFiles::PackagedFiles(std::string os, Where where)
    : m_where(std::move(where)),
      m_haiku(os == "haiku")
{
    if (os != "linux")
    {
        return;
    }

    std::error_code ec;
    if (const auto size = fs::file_size(Fs::path(m_where.dpkg), ec); !ec && size > 0 && !tool("dpkg-query").empty())
    {
        m_dpkg = "dpkg-query";
    }

    const auto exists = [](const std::string& database)
    {
        return Files::isDir(database) && !Files::isLink(database);
    };

    if (std::any_of(m_where.rpm.begin(), m_where.rpm.end(), exists) && !tool("rpm").empty())
    {
        m_rpm = "rpm";
    }
}

std::string PackagedFiles::tool(const std::string& name) const
{
    for (const std::string& dir : m_where.tools)
    {
        if (const std::string found = base::Process::findExecutable(dir + "/" + name); !found.empty())
        {
            return found;
        }
    }

    return {};
}

std::string PackagedFiles::words(const std::string& path, const std::string& package)
{
    return !package.empty() ? path + " belongs to the system package " + package + "; only that one may change it"
                            : "cannot tell whether " + path + " belongs to a system package, so it stays as it is";
}

std::optional<std::string> PackagedFiles::keeper(const std::string& path, Change change)
{
    if (m_haiku)
    {
        return haikuRefusal(path, false).empty() ? std::nullopt : std::optional(std::string());
    }

    if ((m_dpkg.empty() && m_rpm.empty()) || !Files::existsAny(path))
    {
        return std::nullopt;
    }

    const std::string place = real(path);
    const Owner owner = ownerOf(place);
    const bool fine = owner.known && (owner.package.empty() || (change == Change::Edit && isConfig(place, owner)));

    return fine ? std::nullopt : std::optional(owner.package);
}

std::string PackagedFiles::refusal(const std::string& path, Change change)
{
    if (m_haiku)
    {
        return haikuRefusal(path, false);
    }

    const auto package = keeper(path, change);

    return package ? words(path, *package) : std::string();
}

std::string PackagedFiles::folderRefusal(const std::string& path)
{
    if (m_haiku)
    {
        return haikuRefusal(path, true);
    }

    if ((m_dpkg.empty() && m_rpm.empty()) || !Files::existsAny(path))
    {
        return {};
    }

    // dpkg knows the folders of its files, too; rpm needn't
    const std::string place = real(path);
    Owner owner = ownerOf(place);

    if (owner.known && owner.package.empty() && !m_rpm.empty() && !Files::isLink(path))
    {
        std::vector<std::string> all;
        std::error_code ec;

        fs::recursive_directory_iterator it(Fs::path(place), ec);
        for (; !ec && it != fs::recursive_directory_iterator(); it.increment(ec))
        {
            all.push_back(Fs::utf8(it->path()));
        }

        owner = rpmOwner(all);
        owner.known = owner.known && !ec;
    }

    return owner.known && owner.package.empty() ? std::string() : words(path, owner.package);
}

// Its packages are mounted: everything in these folders but a few is theirs.
std::string PackagedFiles::haikuRefusal(const std::string& path, bool withContent) const
{
    const std::string place = real(path);
    for (const std::string& root : { std::string("/boot/system"), m_where.haikuHome + "/config" })
    {
        const auto isOpen = [&](const char* name)
        {
            return under(place, root + "/" + name);
        };

        const bool open = isOpen("non-packaged") || isOpen("settings") || isOpen("var") || isOpen("cache");
        if ((under(place, root) && !open) || (withContent && under(root, place)))
        {
            return path + " belongs to the system's packages; only they may change it";
        }
    }

    return {};
}

bool PackagedFiles::under(const std::string& path, const std::string& folder)
{
    return path == folder || path.starts_with(folder + "/");
}

// Links in the folders above are followed (/bin is /usr/bin), the last part stays what it is.
std::string PackagedFiles::real(const std::string& path)
{
    const fs::path clean = Fs::path(Fs::absolutePath(path));
    std::error_code ec;
    const fs::path folder = fs::weakly_canonical(clean.parent_path(), ec);

    return ec ? Fs::utf8(clean) : Fs::utf8(folder / clean.filename());
}

// dpkg knows a file by the name its package gave it, which can be from before /bin became /usr/bin.
std::vector<std::string> PackagedFiles::spellings(const std::string& real)
{
    std::vector<std::string> all = { real };

    if (real.starts_with("/usr/bin/") || real.starts_with("/usr/sbin/") || real.starts_with("/usr/lib"))
    {
        all.push_back(real.substr(4));
    }

    return all;
}

bool PackagedFiles::isFree(const std::string& real) const
{
    const auto holds = [&](const std::string& folder)
    {
        return under(real, folder);
    };

    return std::any_of(m_free.begin(), m_free.end(), holds);
}

PackagedFiles::Owner PackagedFiles::ownerOf(const std::string& real)
{
    Owner owner = m_dpkg.empty() ? Owner() : dpkgOwner(real);
    if (!owner.known || !owner.package.empty() || m_rpm.empty())
    {
        return owner;
    }

    // a whole folder at once: most have nothing of a package in them
    const std::string folder = Files::folderOf(real);

    if (m_free.contains("rpm:" + folder))
    {
        return {};
    }

    std::vector<std::string> all;
    if (m_listed.insert("rpm:" + folder).second)
    {
        bool ok = false;

        for (const std::string& name : Files::list(folder, &ok))
        {
            all.push_back(folder + "/" + name);
        }

        const Owner any = ok ? rpmOwner(all) : Owner{ false, {}, true };
        if (any.known && any.package.empty())
        {
            m_free.insert("rpm:" + folder);
            return {};
        }
    }

    return rpmOwner({ real });
}

PackagedFiles::Owner PackagedFiles::rpmOwner(const std::vector<std::string>& paths) const
{
    static constexpr std::size_t kAtOnce = 500;
    const std::string program = tool(m_rpm);
    for (std::size_t from = 0; from < paths.size(); from += kAtOnce)
    {
        std::vector<std::string> args = { "-qf", "--qf", "package %{NAME}\n", "--" };
        const auto end = std::min(paths.size(), from + kAtOnce);

        // no package has a file with a line break in its name, and the answer couldn't be read
        const auto isPlain = [](const std::string& path)
        {
            return path.find('\n') == std::string::npos;
        };

        std::copy_if(paths.begin() + std::ptrdiff_t(from), paths.begin() + std::ptrdiff_t(end),
                     std::back_inserter(args), isPlain);

        if (args.size() == 4)
        {
            continue;
        }

        const auto said = run(program, args, 255);
        const auto package = said ? readRpm(*said) : std::nullopt;

        if (!package)
        {
            return { false, {}, true };
        }

        if (!package->empty())
        {
            return { true, *package, true };
        }
    }

    return { true, {}, true };
}

// dpkg has the folders of its files on its lists. So nothing below a folder that isn't there is a package's, which one
// question settles for all of it.
PackagedFiles::Owner PackagedFiles::dpkgOwner(const std::string& real)
{
    if (isFree(real))
    {
        return {};
    }

    if (const auto it = m_owners.find(real); it != m_owners.end())
    {
        return { true, it->second };
    }

    std::vector<std::string> asked;
    std::vector<std::string> above;

    for (std::string d = Files::folderOf(real); d.size() > 1 && above.size() < 200; d = Files::folderOf(d))
    {
        above.push_back(d);
    }

    asked = above;
    asked.push_back(real);

    if (const std::string folder = Files::folderOf(real); m_listed.insert(folder).second)
    {
        bool ok = false;
        for (const std::string& name : Files::list(folder, &ok))
        {
            asked.push_back(folder + "/" + name);
        }
    }

    const auto found = askDpkg(asked);

    if (!found)
    {
        return { false, {} };
    }

    for (auto it = above.rbegin(); it != above.rend(); ++it)
    {
        if (!found->contains(*it))
        {
            m_free.insert(*it);
            return {};
        }
    }

    for (const std::string& path : asked)
    {
        const auto it = found->find(path);

        m_owners[path] = it == found->end() ? std::string() : it->second;
    }

    return { true, m_owners[real] };
}

std::optional<std::map<std::string, std::string>> PackagedFiles::askDpkg(const std::vector<std::string>& paths) const
{
    static constexpr std::size_t kAtOnce = 1000;
    const std::string program = tool(m_dpkg);
    std::map<std::string, std::string> all;

    for (std::size_t from = 0; from < paths.size(); from += kAtOnce)
    {
        std::vector<std::string> args = { "-S", "--" };

        for (std::size_t i = from; i < std::min(paths.size(), from + kAtOnce); ++i)
        {
            for (const std::string& spelling : spellings(paths[i]))
            {
                args.push_back(escaped(spelling));
            }
        }

        const auto said = run(program, args, 1); // 1: some belong to none
        const auto found = said ? readDpkg(*said) : std::nullopt;

        if (!found)
        {
            return std::nullopt;
        }

        for (const std::string& path : paths)
        {
            for (const std::string& spelling : spellings(path))
            {
                if (const auto it = found->find(spelling); it != found->end())
                {
                    all.emplace(path, it->second);
                }
            }
        }
    }

    return all;
}

bool PackagedFiles::isConfig(const std::string& real, const Owner& owner)
{
    const auto [it, isNew] = m_config.try_emplace(owner.package);

    if (isNew)
    {
        const auto said =
            owner.byRpm
                ? run(tool(m_rpm), { "-q", "--qf", "[%{FILEFLAGS:fflags}|%{FILENAMES}\n]", "--", owner.package }, 0)
                : run(tool(m_dpkg), { "-W", "-f", "${Conffiles}\n", "--", owner.package }, 0);

        it->second = owner.byRpm ? readRpmConfig(said.value_or("")) : readConffiles(said.value_or(""));
    }

    const auto listed = [&](const std::string& spelling)
    {
        return it->second.contains(spelling);
    };

    const auto all = spellings(real);

    return std::any_of(all.begin(), all.end(), listed);
}

std::string PackagedFiles::escaped(const std::string& path)
{
    std::string out;

    for (const char c : path)
    {
        if (c == '*' || c == '?' || c == '[' || c == '\\')
        {
            out += '\\';
        }

        out += c;
    }

    return out;
}

// "coreutils: /usr/bin/ls", "libc6:arm64, libc6:i386: /usr/share/doc/libc6", and lines about diversions, which name
// files that have a line of their own.
std::optional<std::map<std::string, std::string>> PackagedFiles::readDpkg(const std::string& output)
{
    std::map<std::string, std::string> all;

    for (const std::string& line : Text::split(output, '\n'))
    {
        if (line.empty() || line.starts_with("diversion by ") || line.starts_with("local diversion "))
        {
            continue;
        }

        const auto at = line.find(": /");

        if (at == std::string::npos || at == 0)
        {
            return std::nullopt;
        }

        all.emplace(line.substr(at + 2), line.substr(0, line.find_first_of(":,")));
    }

    return all;
}

std::optional<std::string> PackagedFiles::readRpm(const std::string& output)
{
    static const std::string head = "package ";
    std::string first;

    for (const std::string& line : Text::split(output, '\n'))
    {
        if (line.empty() || (line.starts_with("file ") && line.ends_with(" is not owned by any package")) ||
            (line.starts_with("error: file ") && line.ends_with(": No such file or directory")))
        {
            continue;
        }

        if (!line.starts_with(head) || line.size() == head.size() || line.find(' ', head.size()) != std::string::npos)
        {
            return std::nullopt;
        }

        first = first.empty() ? line.substr(head.size()) : first;
    }

    return first;
}

// " /etc/bash.bashrc 89269e1298235f1b12b4c16e4065ad0d", with " obsolete" for one the package no longer has
std::set<std::string> PackagedFiles::readConffiles(const std::string& output)
{
    std::set<std::string> all;

    for (const std::string& line : Text::split(output, '\n'))
    {
        const std::string text = Text::trimmed(line.ends_with(" obsolete") ? line.substr(0, line.size() - 9) : line);
        if (const auto space = text.rfind(' '); text.starts_with("/") && space != std::string::npos)
        {
            all.insert(text.substr(0, space));
        }
    }

    return all;
}

// "cn|/etc/profile": the flags, with a "c" for configuration
std::set<std::string> PackagedFiles::readRpmConfig(const std::string& output)
{
    std::set<std::string> all;

    for (const std::string& line : Text::split(output, '\n'))
    {
        const auto bar = line.find('|');
        if (bar != std::string::npos && line.substr(0, bar).find('c') != std::string::npos)
        {
            all.insert(line.substr(bar + 1));
        }
    }

    return all;
}

std::optional<std::string> PackagedFiles::run(const std::string& program, const std::vector<std::string>& args,
                                              int mostExit) const
{
    if (program.empty())
    {
        return std::nullopt;
    }

    base::Environment env = base::Environment::scrubbed("linux");

    env.insert("PATH", Text::join(m_where.tools, ":"));
    env.insert("LC_ALL", "C");
    env.insert("LANG", "C");

    base::Process::Options options;
    options.timeoutMs = 60000;
    options.mergeStderr = false;
    options.discardStderr = true;
    options.workingDir = "/";
    options.environment = env;

    const auto said = base::Process::run(program, args, options);
    const bool ended = said.started && !said.timedOut && !said.crashed && said.exitCode >= 0;

    return ended && said.exitCode <= mostExit ? std::optional(said.output) : std::nullopt;
}

} // namespace updraft::uds
