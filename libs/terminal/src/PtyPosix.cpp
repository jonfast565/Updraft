#include "updraft/terminal/Pty.h"

#include "updraft/base/Fs.h"

#include <algorithm>
#include <atomic>
#include <cerrno>
#include <chrono>
#include <csignal>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <mutex>
#include <thread>

#include <fcntl.h>
#include <poll.h>
#include <pwd.h>
#include <sys/ioctl.h>
#include <sys/wait.h>
#include <termios.h>
#include <unistd.h>
#include <utility>

namespace updraft::terminal
{

namespace
{

// Everything the child needs, made before fork(): in between, only async-signal-safe calls are allowed.
struct Child
{
    std::vector<std::string> words, vars;
    std::vector<char*> argv, envp;
    std::string program, dir;
    int maxFd = 0;

    explicit Child(const Pty::Options& o)
        : words(o.args),
          vars(o.environment.entries()),
          program(o.program),
          dir(o.workingDir)
    {
        const std::size_t slash = program.rfind('/');
        words.insert(
            words.begin(),
            "-" + program.substr(slash == std::string::npos ? 0 : slash + 1)); // a login shell: it reads the profile

        for (std::string& s : words)
        {
            argv.push_back(s.data());
        }

        for (std::string& s : vars)
        {
            envp.push_back(s.data());
        }

        argv.push_back(nullptr);
        envp.push_back(nullptr);
        const long open = ::sysconf(_SC_OPEN_MAX);
        maxFd = int(std::clamp(open, 256L, 65536L));
    }

    // In the child. `report` gets errno when the program cannot be started; it closes by itself when it can.
    [[noreturn]] void run(int tty, int report) const
    {
        ::setsid();
        ::ioctl(tty, TIOCSCTTY, 0);
        const int kept = ::fcntl(report, F_DUPFD_CLOEXEC, 10); // out of the way of 0 to 3

        for (int fd = 0; fd < 3; ++fd)
        {
            ::dup2(tty, fd);
        }

        for (int fd = 3; fd < maxFd; ++fd)
        {
            if (fd != kept)
            {
                ::close(fd);
            }
        }

        sigset_t none;
        sigemptyset(&none);
        ::sigprocmask(SIG_SETMASK, &none, nullptr);

        for (int s = 1; s < 32; ++s)
        {
            if (s != SIGKILL && s != SIGSTOP)
            {
                ::signal(s, SIG_DFL);
            }
        }

        if (dir.empty() || ::chdir(dir.c_str()) != 0)
        {
            (void)!::chdir("/");
        }

        ::execve(program.c_str(), argv.data(), envp.data());
        const int e = errno;
        (void)!::write(kept, &e, sizeof e);
        ::_exit(127);
    }
};

class PosixPty final : public Pty
{
public:
    PosixPty(int master, pid_t pid)
        : m_master(master),
          m_pid(pid)
    {}

    ~PosixPty() override
    {
        hangUp();
        ::close(m_master); // before waiting: macOS lets no program exit whose last output is still unread

        for (int i = 0; i < 100 && !reap(); ++i)
        {
            std::this_thread::sleep_for(std::chrono::milliseconds(10));
        }

        kill(SIGKILL);

        while (!reap())
        {
            std::this_thread::sleep_for(std::chrono::milliseconds(5));
        }
    }

    bool read(std::string* out, std::size_t max) override
    {
        out->resize(max);

        while (!m_hungUp)
        {
            if (!ready(POLLIN))
            {
                if (reap())
                {
                    return false; // something it left behind may still hold the terminal open
                }

                continue;
            }

            const ssize_t n = ::read(m_master, out->data(), max);

            if (n > 0)
            {
                out->resize(std::size_t(n));
                return true;
            }

            if (n < 0 && (errno == EINTR || errno == EAGAIN))
            {
                continue;
            }

            return false; // Linux says EIO here, macOS end of file
        }

        return false;
    }

    bool write(std::string_view data) override
    {
        while (!data.empty())
        {
            if (m_hungUp)
            {
                return false;
            }

            if (!ready(POLLOUT))
            {
                if (reap())
                {
                    return false;
                }

                continue;
            }

            const ssize_t n = ::write(m_master, data.data(), data.size());
            if (n > 0)
            {
                data.remove_prefix(std::size_t(n));
            }
            else if (n < 0 && errno != EINTR && errno != EAGAIN)
            {
                return false;
            }
        }

        return true;
    }

    void resize(int cols, int rows) override
    {
        winsize w = sizeOf(cols, rows);
        ::ioctl(m_master, TIOCSWINSZ, &w);
    }

    // What runs in the foreground hears it too, as when a terminal window is closed.
    void hangUp() override
    {
        if (m_hungUp.exchange(true))
        {
            return;
        }

        m_foreground = ::tcgetpgrp(m_master);
        kill(SIGHUP);
        kill(SIGCONT);
    }

    std::optional<int> exitCode() override
    {
        for (int i = 0; i < 100 && !reap(); ++i)
        {
            std::this_thread::sleep_for(std::chrono::milliseconds(10));
        }

        const std::lock_guard lock(m_lock);

        if (!m_reaped || m_hungUp)
        {
            return std::nullopt;
        }

        return WIFEXITED(m_status) ? WEXITSTATUS(m_status) : 128 + WTERMSIG(m_status);
    }

    static winsize sizeOf(int cols, int rows)
    {
        winsize w{};
        w.ws_col = static_cast<unsigned short>(cols);
        w.ws_row = static_cast<unsigned short>(rows);
        return w;
    }

private:
    bool ready(short what) const
    {
        pollfd p{ m_master, what, 0 };
        return ::poll(&p, 1, 100) > 0;
    }

    bool reap()
    {
        const std::lock_guard lock(m_lock);

        if (!m_reaped && ::waitpid(m_pid, &m_status, WNOHANG) == m_pid)
        {
            m_reaped = true;
        }

        return m_reaped;
    }

    void kill(int signal)
    {
        const std::lock_guard lock(m_lock);

        if (!m_reaped)
        {
            ::kill(-m_pid, signal); // not after it was reaped: the number may be another's
        }

        if (m_foreground > 1 && m_foreground != m_pid && m_foreground != ::getpgrp())
        {
            ::kill(-m_foreground, signal);
        }
    }

    const int m_master;
    const pid_t m_pid;
    pid_t m_foreground = 0;
    std::atomic<bool> m_hungUp{ false };
    std::mutex m_lock;
    bool m_reaped = false;
    int m_status = 0;
};

struct Fd
{
    int fd = -1;

    ~Fd()
    {
        if (fd >= 0)
        {
            ::close(fd);
        }
    }

    int release() { return std::exchange(fd, -1); }
};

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

} // namespace

std::optional<Shell> Shell::find(const std::string& configured, std::string* why)
{
    Shell s;
    std::string login;

    if (const passwd* p = ::getpwuid(::getuid()))
    {
        s.account = p->pw_name;
        s.home = p->pw_dir;
        login = p->pw_shell;
    }

    std::vector<std::string> tries{ login, "/bin/zsh", "/bin/bash", "/bin/sh" };

    if (!configured.empty())
    {
        tries = { configured };
    }

    const auto it = std::find_if(tries.begin(), tries.end(), &usable);

    if (it == tries.end())
    {
        if (why)
        {
            *why = configured.empty() ? "there is no shell here" : configured + " cannot be run";
        }

        return std::nullopt;
    }

    s.program = *it;
    return s;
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

std::unique_ptr<Pty> Pty::start(const Options& o, std::string* why)
{
    Fd master, slave, readEnd, writeEnd;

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
