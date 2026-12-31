// +--------------------------------------------------------------------------------------------------+
// | File:        HelperLink.h                                                                        |
// | Description: The boot server's line to the boot helper (libs/boot_helper): asks which network it |
// |              has, then lets it run dnsmasq there.                                                |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-30                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/agent_work/Export.h"
#include "updraft/boot_net/BootHost.h"
#include "updraft/boot_net/BootNetwork.h"
#include "updraft/boot_net/DhcpLease.h"
#include "updraft/boot_net/Problem.h"
#include "updraft/io/Reactor.h"
#include "updraft/io/Timer.h"
#include "updraft/ipc/AsyncClient.h"

#include <chrono>
#include <functional>
#include <memory>
#include <string>
#include <vector>

namespace updraft::agent
{

// The boot server's line to the boot helper (libs/boot_helper): asks which network it has, then lets it run dnsmasq
// there. A helper that is missing, refuses or goes away is tried again until this goes away; dnsmasq ends with the
// connection. Reactor's thread only.
class UPDRAFT_AGENT_WORK_EXPORT HelperLink
{
public:
    struct Events
    {
        std::function<boot_net::Problem(const boot_net::BootNetwork&)> network; // no problem: go on, dnsmasq may run
        std::function<void()> running;
        std::function<void(const boot_net::DhcpLease&)> lease;
        std::function<void(const boot_net::Problem&)> problem; // tried again by itself
    };

    HelperLink(io::Reactor& reactor, std::string socket, std::chrono::milliseconds retry, Events events);
    HelperLink(const HelperLink&) = delete;
    HelperLink& operator=(const HelperLink&) = delete;

    void start() { connect(); }

    void setHosts(std::vector<boot_net::BootHost> hosts);

private:
    void connect();
    void onNetwork(const ipc::Reply& reply);
    void serve();
    void onServed(const ipc::Reply& reply);
    void onEvent(const std::string& name, const base::Json& params);
    void failed(const boot_net::Problem& problem);
    static boot_net::Problem problemIn(const base::Json& answer);

    io::Reactor& m_reactor;
    std::string m_socket;
    std::chrono::milliseconds m_every;
    Events m_events;
    std::vector<boot_net::BootHost> m_hosts;
    bool m_known = false; // the network is taken: hosts may be sent
    bool m_running = false;
    io::Timer m_retry;
    std::unique_ptr<ipc::AsyncClient> m_client;
};

} // namespace updraft::agent
