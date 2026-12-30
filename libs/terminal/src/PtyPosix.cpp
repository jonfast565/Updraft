#include "Child.h"
#include "Fd.h"
#include "PosixPty.h"
#include "updraft/base/Fs.h"
#include "updraft/terminal/Pty.h"
#include "updraft/terminal/Shell.h"

#include <cerrno>
#include <csignal>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fcntl.h>
#include <poll.h>
#include <pwd.h>
#include <sys/ioctl.h>
#include <sys/wait.h>
#include <termios.h>
#include <unistd.h>
#include <algorithm>

namespace updraft::terminal
{

namespace
{

bool failed(std::string* why, const char* what)
{
    if (why)
    {
        *why = std::string(what) + ": " + std::strerror(errno);
    }

    return false;
}

bool openPair(Fd* master, Fd* slave, std::string* why)
{
    master->fd = ::posix_openpt(O_RDWR | O_NOCTTY);

    if (master->fd < 0)
    {
        return failed(why, "no pseudoterminal");
    }

    ::fcntl(master->fd, F_SETFD, FD_CLOEXEC);

    if (::grantpt(master->fd) != 0 || ::unlockpt(master->fd) != 0)
    {
        return failed(why, "no pseudoterminal");
    }

    const char* name = ::ptsname(master->fd);
    if (name)
    {
        slave->fd = ::open(name, O_RDWR | O_NOCTTY | O_CLOEXEC);
    }

    return slave->fd >= 0 || failed(why, "no pseudoterminal");
}

bool isFile(const std::string& p)
{
    std::error_code none;

    return std::filesystem::is_regular_file(base::Fs::path(p), none);
}

bool usable(const std::string& program)
{
    const std::string name = program.substr(program.rfind('/') + 1);

    return program.starts_with('/') && name != "false" && name != "nologin" && ::access(program.c_str(), X_OK) == 0 &&
           isFile(program);
}

}

std::optional<Shell> Shell::find(const std::string& configured, std::string* why)
{
    Shell shell;
    std::string login;

    if (const passwd* otherPasswd = ::getpwuid(::getuid()))
    {
        shell.account = otherPasswd->pw_name;
        shell.home = otherPasswd->pw_dir;
        login = otherPasswd->pw_shell;
    }

    std::vector<std::string> tries{ login, "/bin/zsh", "/bin/bash", "/bin/sh" };

    if (!configured.empty())
    {
        tries = { configured };
    }

    const auto it = std::ranges::find_if(tries, &usable);

    if (it == tries.end())
    {
        if (why)
        {
            *why = configured.empty() ? "there is no shell here" : configured + " cannot be run";
        }

        return std::nullopt;
    }

    shell.program = *it;
    return shell;
}

base::Environment Shell::environment(base::Environment clean) const
{
    clean.insert("TERM", "xterm-256color");
    clean.insert("COLORTERM", "truecolor");
    clean.insert("SHELL", program);

    if (!clean.contains("HOME") && !home.empty())
    {
        clean.insert("HOME", home);
    }

    if (!account.empty())
    {
        for (const char* k : { "USER", "LOGNAME" })
        {
            clean.insert(k, account);
        }
    }

#ifdef __APPLE__
    const char* utf8 = "en_US.UTF-8";
#else
    const char* utf8 = "C.UTF-8";
#endif

    if (!clean.contains("LC_ALL") && !clean.contains("LANG"))
    {
        clean.insert("LANG", utf8);
    }

    return clean;
}

bool Pty::possible()
{
    return true;
}

std::unique_ptr<Pty> Pty::start(const Options& o, std::string* why)
{
    Fd master;
    Fd slave;
    Fd readEnd;
    Fd writeEnd;

    if (!openPair(&master, &slave, why))
    {
        return nullptr;
    }

    winsize size = PosixPty::sizeOf(o.cols, o.rows);

    ::ioctl(master.fd, TIOCSWINSZ, &size);

    int report[2];

    if (::pipe(report) != 0)
    {
        failed(why, "no pipe");
        return nullptr;
    }

    readEnd.fd = report[0];
    writeEnd.fd = report[1];

    for (const int fd : report)
    {
        ::fcntl(fd, F_SETFD, FD_CLOEXEC);
    }

    const Child child(o);
    const pid_t pid = ::fork();

    if (pid < 0)
    {
        failed(why, "no process");
        return nullptr;
    }

    if (pid == 0)
    {
        child.run(slave.fd, writeEnd.fd);
    }

    ::close(writeEnd.release());

    int e = 0;
    ssize_t n = 0;

    do
    {
        n = ::read(readEnd.fd, &e, sizeof e);
    } while (n < 0 && errno == EINTR);

    if (n > 0)
    {
        while (::waitpid(pid, nullptr, 0) < 0 && errno == EINTR)
        {
        }

        errno = e;
        failed(why, "it cannot be started");
        return nullptr;
    }

    ::fcntl(master.fd, F_SETFL, O_RDWR | O_NONBLOCK);
    return std::make_unique<PosixPty>(master.release(), pid);
}

} // namespace updraft::terminal
