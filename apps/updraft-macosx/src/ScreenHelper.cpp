#include "ScreenHelper.h"

#include "PairedLine.h"
#include "updraft/legacy/SessionCommand.h"

#include <SystemConfiguration/SystemConfiguration.h>

#include <csignal>
#include <cstdlib>
#include <cstring>
#include <fcntl.h>
#include <memory>
#include <sys/mman.h>
#include <sys/stat.h>
#include <sys/sysctl.h>
#include <sys/wait.h>
#include <unistd.h>
#include <utility>
#include <vector>

namespace updraft::macosx
{

using legacy::FarScreen;
using legacy::SessionCommand;

bool ScreenHelper::there() const
{
    return access(m_program.c_str(), X_OK) == 0;
}

bool ScreenHelper::trusted() const
{
    if (geteuid() != 0)
    {
        return true; // it gets no more than this user has
    }

    // the program, and the folders up to the client's own, which MacOSXHost::distrust looked at
    std::string path = m_program;
    for (int i = 0; i < 4; ++i, path.resize(path.rfind('/')))
    {
        struct stat info;
        if (lstat(path.c_str(), &info) != 0 || !(S_ISREG(info.st_mode) || S_ISDIR(info.st_mode)) || info.st_uid != 0 ||
            (info.st_mode & (S_IWGRP | S_IWOTH)))
        {
            return false;
        }
    }

    return true;
}

int ScreenHelper::consoleUser()
{
    uid_t number = 0;
    const CFStringRef name = SCDynamicStoreCopyConsoleUser(nullptr, &number, nullptr);

    if (!name)
    {
        return 0;
    }

    const bool person = CFStringCompare(name, CFSTR("loginwindow"), 0) != kCFCompareEqualTo;

    CFRelease(name);
    return person ? int(number) : 0;
}

// The Dock runs in everybody's session and in nobody else's.
int ScreenHelper::dockOf(int user)
{
    int what[] = { CTL_KERN, KERN_PROC, KERN_PROC_UID, user };
    std::size_t size = 0;

    if (sysctl(what, 4, nullptr, &size, nullptr, 0) != 0)
    {
        return 0;
    }

    std::vector<kinfo_proc> all(size / sizeof(kinfo_proc) + 16);

    size = all.size() * sizeof(kinfo_proc);

    if (sysctl(what, 4, all.data(), &size, nullptr, 0) != 0)
    {
        return 0;
    }

    all.resize(size / sizeof(kinfo_proc));

    for (const kinfo_proc& one : all)
    {
        if (std::strcmp(one.kp_proc.p_comm, "Dock") == 0)
        {
            return one.kp_proc.p_pid;
        }
    }

    return 0;
}

bool ScreenHelper::share()
{
    std::string name = "/tmp/updraft-screen.XXXXXX";

    m_file = mkstemp(name.data()); // for its owner alone

    if (m_file < 0)
    {
        return false;
    }

    unlink(name.c_str());
    fcntl(m_file, F_SETFD, FD_CLOEXEC);

    if (ftruncate(m_file, off_t(FarScreen::kMemory)) != 0)
    {
        return false;
    }

    void* at = mmap(nullptr, FarScreen::kMemory, PROT_READ | PROT_WRITE, MAP_SHARED, m_file, 0);

    m_memory = at == MAP_FAILED ? nullptr : static_cast<std::uint8_t*>(at);
    return m_memory != nullptr;
}

std::optional<FarScreen::Helper> ScreenHelper::start()
{
    stop();

    const int user = consoleUser();
    const bool root = geteuid() == 0;

    if (user <= 0 || (!root && user != int(geteuid())) || !there() || !trusted() || !share())
    {
        stop();
        return std::nullopt;
    }

    std::vector<std::string> line = root ? SessionCommand::line(m_version, { user, dockOf(user) }, m_program)
                                         : std::vector<std::string>{ m_program, std::to_string(user) };
    int ends[2] = { -1, -1 };

    if (line.empty() || socketpair(AF_UNIX, SOCK_STREAM, 0, ends) != 0)
    {
        stop();
        return std::nullopt;
    }

    std::vector<char*> argv;

    for (std::string& part : line)
    {
        argv.push_back(part.data());
    }

    argv.push_back(nullptr);
    fcntl(ends[0], F_SETFD, FD_CLOEXEC);
    m_child = fork();

    if (m_child == 0)
    {
        become(argv.data(), ends[1], m_file);
    }

    close(ends[1]);

    auto paired = std::make_unique<PairedLine>(ends[0], kPatience);

    if (m_child < 0)
    {
        stop();
        return std::nullopt;
    }

    return FarScreen::Helper
    {
        std::move(paired),
        m_memory,
        FarScreen::kMemory
    };
}

void ScreenHelper::become(char* const* argv, int line, int memory)
{
    // above the places they go to, so that neither is overwritten
    const int high = fcntl(line, F_DUPFD, 10);
    const int shared = fcntl(memory, F_DUPFD, 10);

    const int nothing = open("/dev/null", O_RDWR);
    for (int i = 0; i < 3; ++i)
    {
        dup2(nothing, i);
    }

    if (dup2(high, kLine) < 0 || dup2(shared, kMemory) < 0)
    {
        _exit(1);
    }

    const int last = getdtablesize();
    for (int i = kMemory + 1; i < last; ++i)
    {
        close(i);
    }

    char path[] = "PATH=/usr/bin:/bin:/usr/sbin:/sbin";
    char* clean[] = { path, nullptr };

    execve(argv[0], argv, clean);
    _exit(1);
}

// Its line is closed by now, and it ends when it sees that.
void ScreenHelper::stop()
{
    if (m_child > 0)
    {
        constexpr int kTurns = 40;
        int status = 0;
        int turn = 0;

        while (waitpid(m_child, &status, WNOHANG) == 0 && ++turn < kTurns)
        {
            usleep(50000);
        }

        if (turn == kTurns)
        {
            kill(m_child, SIGKILL);
            waitpid(m_child, &status, 0);
        }
    }

    m_child = -1;

    if (m_memory)
    {
        munmap(m_memory, FarScreen::kMemory);
    }

    m_memory = nullptr;

    if (m_file >= 0)
    {
        close(m_file);
    }

    m_file = -1;
}

} // namespace updraft::macosx
