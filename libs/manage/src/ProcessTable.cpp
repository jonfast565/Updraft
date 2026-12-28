#include "updraft/manage/ProcessTable.h"

#include "MacProcess.h"
#include "Proc.h"
#include "updraft/base/Fs.h"
#include "updraft/base/Process.h"
#include "updraft/base/Text.h"

#include <algorithm>
#include <chrono>
#include <filesystem>
#include <functional>
#include <set>
#include <thread>
#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#else
#include <cerrno>
#include <csignal>
#include <pwd.h>
#include <unistd.h>
#endif
#ifdef __linux__
#include <sys/syscall.h>
#endif
#ifdef __APPLE__
#include <libproc.h>
#include <mach/mach_time.h>
#include <sys/sysctl.h>
#endif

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
        stat->user = user(Proc::uid(Proc::read(dir + "/status")));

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

std::vector<Process> ProcessTable::own()
{
#ifdef _WIN32
    return ownOf(list(), std::uint64_t(GetCurrentProcessId()));
#else
    return forPerson() ? ownOf(list(), std::uint64_t(getpid())) : std::vector<Process>{};
#endif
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

    const std::string asked = force ? std::string("force") : ask(*it);

    return asked == "force" ? end(pid, started, force) : asked;
}

#ifndef _WIN32
std::string ProcessTable::user(std::uint32_t uid)
{
    char room[4096];
    passwd entry{};
    passwd* found = nullptr;

    return getpwuid_r(uid, &entry, room, sizeof room, &found) == 0 && found ? found->pw_name : std::to_string(uid);
}

#ifdef __HAIKU__
bool ProcessTable::forPerson()
{
    return true;
} // its one user

#else
bool ProcessTable::forPerson()
{
    return getuid() != 0 && geteuid() == getuid();
}

#endif
std::string ProcessTable::ask(const Process&)
{
    return "force";
} // SIGTERM is the way to ask, and end() sends it

std::string ProcessTable::end(std::uint64_t pid, std::uint64_t started, bool force)
{
    const auto is = [&]
    {
        const auto currentOne = one(pid);

        return currentOne && currentOne->started == started ? currentOne : std::nullopt;
    };

    const auto p = is();

    if (!p)
    {
        return "gone";
    }

    if (!p->fixed.empty())
    {
        return p->fixed;
    }

    if (const std::string why = tell(*p, force); !why.empty())
    {
        return why;
    }

    for (int i = 0; i < 30; ++i)
    {
        if (!is())
        {
            return {};
        }

        std::this_thread::sleep_for(std::chrono::milliseconds(100));
    }

    return "busy";
}

#endif
#ifdef __linux__
std::vector<Process> ProcessTable::list()
{
    return fromProc("", std::uint64_t(sysconf(_SC_CLK_TCK)), std::uint64_t(sysconf(_SC_PAGESIZE)),
                    std::uint64_t(getpid()));
}

std::optional<Process> ProcessTable::one(std::uint64_t pid)
{
    auto stat = fromStat(Proc::read("/proc/" + std::to_string(pid) + "/stat"), std::uint64_t(sysconf(_SC_CLK_TCK)),
                         std::uint64_t(sysconf(_SC_PAGESIZE)));

    if (stat && (pid == 2 || stat->parent == 2))
    {
        stat->fixed = "system-process";
    }

    if (stat)
    {
        protect(&*stat, std::uint64_t(getpid()));
    }

    return stat;
}

// Through a handle where the kernel has them (5.3): it stands for the process it was opened for, whatever the number is
// used for later.
std::string ProcessTable::tell(const Process& p, bool force)
{
    const int signal = force ? SIGKILL : SIGTERM;

    const auto said = [](long r)
    {
        return r == 0 ? "" : errno == ESRCH ? "gone" : errno == EPERM ? "permission" : "failed";
    };

#ifdef SYS_pidfd_open
    if (const long fd = syscall(SYS_pidfd_open, pid_t(p.pid), 0); fd >= 0)
    {
        const auto now = one(p.pid);
        const std::string why = now && now->started == p.started
                                    ? said(syscall(SYS_pidfd_send_signal, int(fd), signal, nullptr, 0))
                                    : "gone";

        close(int(fd));
        return why;
    }
#endif

    return said(kill(pid_t(p.pid), signal));
}

#endif
#if !(defined(__linux__)) && (defined(__APPLE__))
std::vector<Process> ProcessTable::list()
{
    int mib[4] = { CTL_KERN, KERN_PROC, KERN_PROC_ALL, 0 };
    std::size_t size = 0;

    if (sysctl(mib, 3, nullptr, &size, nullptr, 0) != 0)
    {
        return {};
    }

    std::vector<kinfo_proc> all(size / sizeof(kinfo_proc) + 64);

    size = all.size() * sizeof(kinfo_proc);

    if (sysctl(mib, 3, all.data(), &size, nullptr, 0) != 0)
    {
        return {};
    }

    all.resize(size / sizeof(kinfo_proc));

    std::vector<Process> out;

    for (const kinfo_proc& k : all)
    {
        if (k.kp_proc.p_stat == SZOMB)
        {
            continue;
        }

        Process process = MacProcess::from(k);
        process.command = commandLine(MacProcess::arguments(k.kp_proc.p_pid));
        process.user = user(k.kp_eproc.e_ucred.cr_uid);

        protect(&process, std::uint64_t(getpid()));
        out.push_back(std::move(process));
    }

    return out;
}

std::optional<Process> ProcessTable::one(std::uint64_t pid)
{
    int mib[4] = { CTL_KERN, KERN_PROC, KERN_PROC_PID, int(pid) };
    kinfo_proc k{};

    std::size_t size = sizeof k;
    if (sysctl(mib, 4, &k, &size, nullptr, 0) != 0 || size < sizeof k || k.kp_proc.p_stat == SZOMB)
    {
        return std::nullopt;
    }

    Process process = MacProcess::from(k);

    protect(&process, std::uint64_t(getpid()));
    return process;
}

std::string ProcessTable::tell(const Process& p, bool force)
{
    if (kill(pid_t(p.pid), force ? SIGKILL : SIGTERM) == 0)
    {
        return {};
    }

    return errno == ESRCH ? "gone" : errno == EPERM ? "permission" : "failed";
}

#endif
#if !(defined(__linux__)) && !(defined(__APPLE__)) && (!defined(_WIN32))
std::vector<Process> ProcessTable::list()
{
    return {};
}

std::optional<Process> ProcessTable::one(std::uint64_t)
{
    return std::nullopt;
}

std::string ProcessTable::tell(const Process&, bool)
{
    return "unsupported";
}

#endif

} // namespace updraft::manage
