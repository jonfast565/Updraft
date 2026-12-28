#include "Child.h"

#include "updraft/terminal/Pty.h"

#include <algorithm>
#include <cerrno>
#include <csignal>
#include <cstdlib>
#include <cstring>
#include <fcntl.h>
#include <poll.h>
#include <pwd.h>
#include <sys/ioctl.h>
#include <sys/wait.h>
#include <termios.h>
#include <unistd.h>

namespace updraft::terminal
{

Child::Child(const Pty::Options& o)
    : words(o.args),
      vars(o.environment.entries()),
      program(o.program),
      dir(o.workingDir)
{
    const std::size_t slash = program.rfind('/');

    words.insert(words.begin(),
                 "-" +
                     program.substr(slash == std::string::npos ? 0 : slash + 1)); // a login shell: it reads the profile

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

void Child::run(int tty, int report) const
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

    const int otherErrno = errno;

    (void)!::write(kept, &otherErrno, sizeof otherErrno);
    ::_exit(127);
}

} // namespace updraft::terminal
