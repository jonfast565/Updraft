// +--------------------------------------------------------------------------------------------------+
// | File:        Child.h                                                                             |
// | Description: Everything the child needs, made before fork(): in between, only async-signal-safe  |
// |              calls are allowed.                                                                  |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/terminal/Pty.h"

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

// Everything the child needs, made before fork(): in between, only async-signal-safe calls are allowed.
struct Child
{
    std::vector<std::string> words;
    std::vector<std::string> vars;
    std::vector<char*> argv;
    std::vector<char*> envp;
    std::string program;
    std::string dir;
    int maxFd = 0;

    explicit Child(const Pty::Options& o);

    // In the child. `report` gets errno when the program cannot be started; it closes by itself when it can.
    [[noreturn]] void run(int tty, int report) const;
};

} // namespace updraft::terminal
