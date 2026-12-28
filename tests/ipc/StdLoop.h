// +--------------------------------------------------------------------------------------------------+
// | File:        StdLoop.h                                                                           |
// | Description: Runs the local IPC server tests on the event loop without Qt.                       |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-28                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "Loop.h"
#include "updraft/io/EventLoop.h"

#include <doctest/doctest.h>

#include <cmath>
#ifdef _WIN32
#include <windows.h>
#include <aclapi.h>
#include <sddl.h>
#else
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/un.h>
#include <unistd.h>
#endif
#include <cerrno>
#include <cstdarg>
#include <cstdio>
#include <cstdlib>
#ifdef _WIN32
#include <process.h>
#endif

using namespace updraft;
using namespace std::chrono_literals;

namespace updraft::test::ipc_cases
{

class StdLoop final : public Loop
{
public:
    io::Reactor& reactor() override { return m_loop; }

    void runUntil(const std::function<bool()>& done, int ms) override
    {
        const auto end = std::chrono::steady_clock::now() + std::chrono::milliseconds(ms);

        std::function<void()> tick = [&]
        {
            if (done() || std::chrono::steady_clock::now() > end)
            {
                return m_loop.stop();
            }

            m_loop.after(5ms, tick);
        };

        m_loop.post(tick);
        m_loop.run();
    }

private:
    io::EventLoop m_loop;
};

} // namespace updraft::test::ipc_cases

using namespace updraft::test::ipc_cases;
