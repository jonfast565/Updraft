#include "updraft/manage/ProcessTable.h"

#include "Proc.h"
#include "system/ProcessSource.h"
#include "updraft/base/Fs.h"
#include "updraft/base/Process.h"
#include "updraft/base/Text.h"

#include <algorithm>
#include <filesystem>
#include <set>

namespace updraft::manage
{

using base::Text;

std::string ProcessTable::commandLine(const std::string& nulSeparated)
{
    std::string text = nulSeparated;

    while (!text.empty() && text.back() == '\0')
    {
        text.pop_back();
    }

    std::ranges::replace(text, '\0', ' ');
    return text;
}

// "123 (a name) S 1 ...": the name may hold brackets and spaces itself, so it ends at the last bracket.
std::optional<Process> ProcessTable::fromStat(const std::string& stat, std::uint64_t ticks, std::uint64_t page)
{
    const std::size_t open = stat.find(" (");
    const std::size_t close = stat.rfind(") ");

    if (open == std::string::npos || close == std::string::npos || close < open || ticks == 0)
    {
        return std::nullopt;
    }

    const std::vector<std::string> parts =
        Text::split(std::string_view(stat).substr(close + 2), ' '); // f[0] is field 3

    if (parts.size() < 22 || parts[0] == "Z" || parts[0] == "X")
    {
        return std::nullopt; // one that ended and was not collected is gone
    }

    Process process;
    process.pid = Proc::num(std::string_view(stat).substr(0, open));
    process.name = stat.substr(open + 2, close - open - 2);
    process.parent = Proc::num(parts[1]);
    process.cpuMs = (Proc::num(parts[11]) + Proc::num(parts[12])) * 1000 / ticks;
    process.started = Proc::num(parts[19]);
    process.memory = Proc::num(parts[21]) * page;

    return process.pid ? std::optional(process) : std::nullopt;
}

std::vector<Process> ProcessTable::fromProc(const std::string& root, std::uint64_t ticks, std::uint64_t page,
                                            std::uint64_t self)
{
    std::vector<Process> out;

    std::error_code ec;
    for (std::filesystem::directory_iterator it(base::Fs::path(root + "/proc"), ec), end; !ec && it != end;
         it.increment(ec))
    {
        const std::string dir = base::Fs::utf8(it->path());

        const std::string number = base::Fs::utf8(it->path().filename());
        if (number.find_first_not_of("0123456789") != std::string::npos)
        {
            continue;
        }

        auto stat = fromStat(Proc::read(dir + "/stat"), ticks, page);

        if (!stat)
        {
            continue; // it ended meanwhile
        }

        stat->command = commandLine(Proc::read(dir + "/cmdline"));
        stat->user = ProcessSource::here().userName(Proc::uid(Proc::read(dir + "/status")));

        if (stat->command.empty() && (stat->pid == 2 || stat->parent == 2))
        {
            stat->fixed = "system-process"; // a part of the kernel
        }

        protect(&*stat, self);
        out.push_back(std::move(*stat));
    }

    return out;
}

void ProcessTable::protect(Process* p, std::uint64_t self)
{
    if (p->pid <= 1)
    {
        p->fixed = "system-process";
    }

    if (p->pid == self)
    {
        p->fixed = "own-process";
    }
}

std::vector<Process> ProcessTable::ownOf(std::vector<Process> all, std::uint64_t self)
{
    // Without these the person is signed out, and what is open is lost.
    static const std::set<std::string, std::less<>> session
    {
        "loginwindow", "systemd", "(sd-pam)", "gnome-shell", "gnome-session-b", "gnome-session-c", "plasmashell",
        "kwin_wayland", "kwin_x11", "ksmserver", "startplasma-way", "startplasma-x11", "Xorg", "Xwayland", "sway",
        "xfce4-session", "cinnamon-sessio", "mate-session", "sihost.exe", "userinit.exe", "fontdrvhost.exe"
    };

    static const std::set<std::string, std::less<>> ours{ "updraft", "updraftd", "updraft.exe", "updraftd.exe" };

    auto hasPid = [self](const Process& p)
    {
        return p.pid == self;
    };

    const auto me = std::ranges::find_if(all, std::move(hasPid));

    if (me == all.end() || me->user.empty())
    {
        return {};
    }

    const std::string user = me->user;

    const auto matches = [&user](const Process& p)
    {
        return p.user != user;
    };

    std::erase_if(all, matches);

    for (Process& p : all)
    {
        if (p.fixed.empty() && session.contains(p.name))
        {
            p.fixed = "session-process";
        }

        if (ours.contains(p.name))
        {
            p.fixed = "own-process";
        }
    }

    return all;
}

std::vector<Process> ProcessTable::list()
{
    return ProcessSource::here().list();
}

std::string ProcessTable::end(std::uint64_t pid, std::uint64_t started, bool force)
{
    return ProcessSource::here().end(pid, started, force);
}

bool ProcessTable::forPerson()
{
    return ProcessSource::here().forPerson();
}

std::vector<Process> ProcessTable::own()
{
    const ProcessSource& source = ProcessSource::here();

    return source.forPerson() ? ownOf(source.list(), std::uint64_t(base::Process::currentPid()))
                              : std::vector<Process>{};
}

std::string ProcessTable::endOwn(std::uint64_t pid, std::uint64_t started, bool force)
{
    const auto all = own();

    const auto matches = [&](const Process& p)
    {
        return p.pid == pid && p.started == started;
    };

    const auto it = std::ranges::find_if(all, matches);

    if (it == all.end())
    {
        return "gone";
    }

    if (!it->fixed.empty())
    {
        return it->fixed;
    }

    const std::string asked = force ? std::string("force") : ProcessSource::here().ask(*it);

    return asked == "force" ? end(pid, started, force) : asked;
}

} // namespace updraft::manage
