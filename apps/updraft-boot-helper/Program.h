// +--------------------------------------------------------------------------------------------------+
// | File:        Program.h                                                                           |
// | Description: The boot helper's command line: install, uninstall, status and running it as root's |
// |              service.                                                                            |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-28                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/base/CommandLine.h"
#include "updraft/io/EventLoop.h"

#include <csignal>
#include <cstdlib>
#include <iostream>
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>

using namespace updraft;

class Program
{
public:
    static int main(int argc, char** argv);

private:
    static base::CommandLine commandLine();

    static int fail(const std::string& why)
    {
        std::cerr << "error: " << why << "\n";
        return 1;
    }

    static int install(const base::CommandLine& c);
    static int uninstall(const base::CommandLine& c);
    static int status(const base::CommandLine& c);
    static int run(const base::CommandLine& c);
    static void watchSignals(io::EventLoop& loop);
    static void keepLogSmall(io::EventLoop& loop);

    static void onSignal(int)
    {
        const char c = 1;

        (void)!::write(s_pipe[1], &c, 1);
    }

    static inline int s_pipe[2] = { -1, -1 };
};
