// +--------------------------------------------------------------------------------------------------+
// | File:        ServerProcess.h                                                                     |
// | Description: Runs the fleet server program from a thread in place of the system service that     |
// |              setup installs.                                                                     |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-28                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/base/Process.h"
#include "updraft/fleet_setup/ServerService.h"

#include <atomic>
#include <thread>
#ifndef _WIN32
#include <arpa/inet.h>
#include <netinet/in.h>
#include <sys/socket.h>
#include <unistd.h>
#endif

// Runs a fleet server for a test in place of launchd or systemd, and ends it with the test.
namespace updraft::test
{

class ServerProcess : public fleet_setup::ServerService
{
public:
    ~ServerProcess() override { stop(); }

    std::string problem() const override { return why; }

    std::string start(const Spec& s) override
    {
        if (!refuses.empty())
        {
            return refuses;
        }

        m_stop = false;

        auto work = [this, s]
        {
            base::Process::Options options;
            options.timeoutMs = 120000;
            options.discardOutput = true;

            options.cancelled = [this]
            {
                return m_stop.load();
            };

            base::Process::run(s.program, { "--config", s.config }, options);
        };

        m_thread = std::thread(std::move(work));
        return {};
    }

    std::string replace(const Spec& s) override
    {
        stop();
        return start(s);
    }

    void stop() override
    {
        m_stop = true;
        ++stops;

        if (m_thread.joinable())
        {
            m_thread.join();
        }
    }

    bool running() const { return m_thread.joinable(); }

    std::string why;
    std::string refuses;
    int stops = 0;

    static int freePort()
    {
        const int result = ::socket(AF_INET, SOCK_STREAM, 0);
        sockaddr_in address{};
        address.sin_family = AF_INET;
        address.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
        socklen_t n = sizeof address;
        const bool ok = ::bind(result, reinterpret_cast<sockaddr*>(&address), n) == 0 &&
                        ::getsockname(result, reinterpret_cast<sockaddr*>(&address), &n) == 0;

        ::close(result);
        return ok ? ntohs(address.sin_port) : 0;
    }

private:
    std::atomic<bool> m_stop{ false };
    std::thread m_thread;
};

} // namespace updraft::test
