// +--------------------------------------------------------------------------------------------------+
// | File:        PosixProcessHost.h                                                                  |
// | Description: macOS, Linux and Haiku: signals, and a daemon of the old kind for systems without a |
// |              service manager.                                                                    |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "ProcessHost.h"

#include <string>
#include <unistd.h>

// macOS, Linux and Haiku: signals, and a daemon of the old kind for systems without a service manager.
class PosixProcessHost : public ProcessHost
{
public:
    bool leaveTerminal(const std::string& pidfile) override;
    void prepare() override;
    void watch(updraft::io::EventLoop& loop) override;

private:
    static inline int s_sigPipe[2] = { -1, -1 };

    static void onSignal(int)
    {
        const char c = 1;

        (void)!::write(s_sigPipe[1], &c, 1);
    }
};
