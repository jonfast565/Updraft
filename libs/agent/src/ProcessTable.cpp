#include "updraft/agent/ProcessTable.h"

#include "updraft/base/Fs.h"
#include "updraft/base/Process.h"
#include "updraft/base/Text.h"

#include <algorithm>
#include <chrono>
#include <filesystem>
#include <thread>

#ifndef _WIN32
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

namespace updraft::agent {

using base::Text;
using manage::Process;

namespace {

class Proc {
public:
    // Files under /proc say that they are empty: read to the end, up to a limit.
    static std::string read(const std::string &file)
    {
        return base::Fs::readFile(file, 1024 * 1024).value_or(std::string());
    }
    static std::uint64_t num(std::string_view s)
    {
        std::uint64_t n = 0;
        return Text::toUInt64(s, &n) ? n : 0;
    }
    static std::uint32_t uid(const std::string &status)
    {
        const std::size_t at = status.find("\nUid:");
        if (at == std::string::npos) return 0;
        const std::size_t from = status.find_first_of("0123456789", at), to = status.find_first_not_of("0123456789", from);
        return from == std::string::npos ? 0 : std::uint32_t(num(std::string_view(status).substr(from, to - from)));
    }
};

} // namespace

std::string ProcessTable::commandLine(const std::string &nulSeparated)
{
    std::string s = nulSeparated;
    while (!s.empty() && s.back() == '\0') s.pop_back();
    std::replace(s.begin(), s.end(), '\0', ' ');
    return s;
}

// "123 (a name) S 1 ...": the name may hold brackets and spaces itself, so it ends at the last bracket.
std::optional<Process> ProcessTable::fromStat(const std::string &stat, std::uint64_t ticks, std::uint64_t page)
{
    const std::size_t open = stat.find(" ("), close = stat.rfind(") ");
    if (open == std::string::npos || close == std::string::npos || close < open || ticks == 0) return std::nullopt;
    const std::vector<std::string> f = Text::split(std::string_view(stat).substr(close + 2), ' ');   // f[0] is field 3
    if (f.size() < 22 || f[0] == "Z" || f[0] == "X") return std::nullopt;                              // one that ended and was not collected is gone
    Process p;
    p.pid = Proc::num(std::string_view(stat).substr(0, open));
    p.name = stat.substr(open + 2, close - open - 2);
    p.parent = Proc::num(f[1]);
    p.cpuMs = (Proc::num(f[11]) + Proc::num(f[12])) * 1000 / ticks;
    p.started = Proc::num(f[19]);
    p.memory = Proc::num(f[21]) * page;
    return p.pid ? std::optional(p) : std::nullopt;
}

std::vector<Process> ProcessTable::fromProc(const std::string &root, std::uint64_t ticks, std::uint64_t page, std::uint64_t self)
{
    std::vector<Process> out;
    std::error_code ec;
    for (std::filesystem::directory_iterator it(base::Fs::path(root + "/proc"), ec), end; !ec && it != end; it.increment(ec)) {
        const std::string dir = base::Fs::utf8(it->path()), number = base::Fs::utf8(it->path().filename());
        if (number.find_first_not_of("0123456789") != std::string::npos) continue;
        auto p = fromStat(Proc::read(dir + "/stat"), ticks, page);
        if (!p) continue;   // it ended meanwhile
        p->command = commandLine(Proc::read(dir + "/cmdline"));
        p->user = user(Proc::uid(Proc::read(dir + "/status")));
        if (p->command.empty() && (p->pid == 2 || p->parent == 2)) p->fixed = "system-process";   // a part of the kernel
        protect(&*p, self);
        out.push_back(std::move(*p));
    }
    return out;
}

void ProcessTable::protect(Process *p, std::uint64_t self)
{
    if (p->pid <= 1) p->fixed = "system-process";
    if (p->pid == self) p->fixed = "own-process";
}

#ifndef _WIN32

std::string ProcessTable::user(std::uint32_t uid)
{
    char room[4096];
    passwd entry{}, *found = nullptr;
    return getpwuid_r(uid, &entry, room, sizeof room, &found) == 0 && found ? found->pw_name : std::to_string(uid);
}

std::string ProcessTable::end(std::uint64_t pid, std::uint64_t started, bool force)
{
    const auto is = [&] { const auto p = one(pid); return p && p->started == started ? p : std::nullopt; };
    const auto p = is();
    if (!p) return "gone";
    if (!p->fixed.empty()) return p->fixed;
    if (const std::string why = tell(*p, force); !why.empty()) return why;
    for (int i = 0; i < 30; ++i) {
        if (!is()) return {};
        std::this_thread::sleep_for(std::chrono::milliseconds(100));
    }
    return "busy";
}

#endif

#ifdef __linux__

std::vector<Process> ProcessTable::list() { return fromProc("", std::uint64_t(sysconf(_SC_CLK_TCK)), std::uint64_t(sysconf(_SC_PAGESIZE)), std::uint64_t(getpid())); }

std::optional<Process> ProcessTable::one(std::uint64_t pid)
{
    auto p = fromStat(Proc::read("/proc/" + std::to_string(pid) + "/stat"), std::uint64_t(sysconf(_SC_CLK_TCK)), std::uint64_t(sysconf(_SC_PAGESIZE)));
    if (p && (pid == 2 || p->parent == 2)) p->fixed = "system-process";
    if (p) protect(&*p, std::uint64_t(getpid()));
    return p;
}

// Through a handle where the kernel has them (5.3): it stands for the process it was opened for, whatever the number is used for later.
std::string ProcessTable::tell(const Process &p, bool force)
{
    const int signal = force ? SIGKILL : SIGTERM;
    const auto said = [](long r) { return r == 0 ? "" : errno == ESRCH ? "gone" : errno == EPERM ? "permission" : "failed"; };
#ifdef SYS_pidfd_open
    if (const long fd = syscall(SYS_pidfd_open, pid_t(p.pid), 0); fd >= 0) {
        const auto now = one(p.pid);
        const std::string why = now && now->started == p.started ? said(syscall(SYS_pidfd_send_signal, int(fd), signal, nullptr, 0)) : "gone";
        close(int(fd));
        return why;
    }
#endif
    return said(kill(pid_t(p.pid), signal));
}

#elif defined(__APPLE__)

namespace {

class MacProcess {
public:
    static Process from(const kinfo_proc &k)
    {
        Process p;
        p.pid = std::uint64_t(k.kp_proc.p_pid);
        p.parent = std::uint64_t(k.kp_eproc.e_ppid);
        p.started = std::uint64_t(k.kp_proc.p_starttime.tv_sec) * 1000000U + std::uint64_t(k.kp_proc.p_starttime.tv_usec);
        p.name = k.kp_proc.p_comm;
        char path[PROC_PIDPATHINFO_MAXSIZE];
        if (proc_pidpath(k.kp_proc.p_pid, path, sizeof path) > 0) { const std::string_view whole = path; p.name = whole.substr(whole.rfind('/') + 1); }
        proc_taskinfo t{};
        if (proc_pidinfo(k.kp_proc.p_pid, PROC_PIDTASKINFO, 0, &t, sizeof t) == int(sizeof t)) {
            static const mach_timebase_info_data_t base = [] { mach_timebase_info_data_t b; mach_timebase_info(&b); return b; }();
            p.cpuMs = std::uint64_t(double(t.pti_total_user + t.pti_total_system) * base.numer / base.denom / 1e6);
            p.memory = t.pti_resident_size;
        }
        return p;
    }
    // How many arguments, the program's path, zeros, then the arguments; what comes after them is the environment, which stays out.
    static std::string arguments(int pid)
    {
        int mib[3] = {CTL_KERN, KERN_PROCARGS2, pid};
        std::string raw(256 * 1024, '\0');
        std::size_t size = raw.size();
        if (sysctl(mib, 3, raw.data(), &size, nullptr, 0) != 0 || size <= sizeof(int)) return {};
        int count = 0;
        std::copy_n(raw.data(), sizeof count, reinterpret_cast<char *>(&count));
        raw.resize(size);
        std::size_t from = raw.find('\0', sizeof count);
        if (from != std::string::npos) from = raw.find_first_not_of('\0', from);
        std::size_t to = from;
        for (int i = 0; i < count && to != std::string::npos; ++i) to = raw.find('\0', i ? to + 1 : to);
        return from == std::string::npos || to == std::string::npos ? std::string() : raw.substr(from, to - from);
    }
};

} // namespace

std::vector<Process> ProcessTable::list()
{
    int mib[4] = {CTL_KERN, KERN_PROC, KERN_PROC_ALL, 0};
    std::size_t size = 0;
    if (sysctl(mib, 3, nullptr, &size, nullptr, 0) != 0) return {};
    std::vector<kinfo_proc> all(size / sizeof(kinfo_proc) + 64);
    size = all.size() * sizeof(kinfo_proc);
    if (sysctl(mib, 3, all.data(), &size, nullptr, 0) != 0) return {};
    all.resize(size / sizeof(kinfo_proc));
    std::vector<Process> out;
    for (const kinfo_proc &k : all) {
        if (k.kp_proc.p_stat == SZOMB) continue;
        Process p = MacProcess::from(k);
        p.command = commandLine(MacProcess::arguments(k.kp_proc.p_pid));
        p.user = user(k.kp_eproc.e_ucred.cr_uid);
        protect(&p, std::uint64_t(getpid()));
        out.push_back(std::move(p));
    }
    return out;
}

std::optional<Process> ProcessTable::one(std::uint64_t pid)
{
    int mib[4] = {CTL_KERN, KERN_PROC, KERN_PROC_PID, int(pid)};
    kinfo_proc k{};
    std::size_t size = sizeof k;
    if (sysctl(mib, 4, &k, &size, nullptr, 0) != 0 || size < sizeof k || k.kp_proc.p_stat == SZOMB) return std::nullopt;
    Process p = MacProcess::from(k);
    protect(&p, std::uint64_t(getpid()));
    return p;
}

std::string ProcessTable::tell(const Process &p, bool force)
{
    if (kill(pid_t(p.pid), force ? SIGKILL : SIGTERM) == 0) return {};
    return errno == ESRCH ? "gone" : errno == EPERM ? "permission" : "failed";
}

#elif !defined(_WIN32)

std::vector<Process> ProcessTable::list() { return {}; }
std::optional<Process> ProcessTable::one(std::uint64_t) { return std::nullopt; }
std::string ProcessTable::tell(const Process &, bool) { return "unsupported"; }

#endif

} // namespace updraft::agent
