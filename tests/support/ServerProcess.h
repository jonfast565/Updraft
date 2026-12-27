#pragma once
// Runs a fleet server for a test in place of launchd or systemd, and ends it with the test.
#include "updraft/base/Process.h"
#include "updraft/fleet_setup/ServerService.h"
#include "updraft/secret_store/SecretStore.h"

#include <atomic>
#include <thread>

#ifndef _WIN32
#include <arpa/inet.h>
#include <netinet/in.h>
#include <sys/socket.h>
#include <unistd.h>
#endif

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
        m_thread = std::thread(
            [this, s]
            {
                base::Process::Options o;
                o.timeoutMs = 120000;
                o.discardOutput = true;
                o.cancelled = [this]
                {
                    return m_stop.load();
                };

                base::Process::run(s.program, { "--config", s.config }, o);
            });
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

    std::string why, refuses;
    int stops = 0;

    static int freePort()
    {
        const int s = ::socket(AF_INET, SOCK_STREAM, 0);
        sockaddr_in a{};
        a.sin_family = AF_INET;
        a.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
        socklen_t n = sizeof a;
        const bool ok = ::bind(s, reinterpret_cast<sockaddr*>(&a), n) == 0 &&
                        ::getsockname(s, reinterpret_cast<sockaddr*>(&a), &n) == 0;
        ::close(s);
        return ok ? ntohs(a.sin_port) : 0;
    }

private:
    std::atomic<bool> m_stop{ false };
    std::thread m_thread;
};

// A key store that says it lasts, as the system's does.
class LastingStore : public secret_store::MemoryStore
{
public:
    bool persistent() const override { return true; }

    bool keep(const std::string& name, const std::string& secret, const std::string& label) override
    {
        return !full && MemoryStore::keep(name, secret, label);
    }

    bool full = false;
};

} // namespace updraft::test
