// +--------------------------------------------------------------------------------------------------+
// | File:        BootHelper.h                                                                        |
// | Description: The service: answers one agent, that of the account its config names, over a local  |
// |              socket (boot_net::HelperWire), and runs dnsmasq for it. dnsmasq runs only while     |
// |              that agent is connected and asked for it: when the agent goes, DHCP goes.           |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/boot_helper/Export.h"
#include "updraft/boot_helper/HelperConfig.h"
#include "updraft/boot_helper/HelperPlaces.h"
#include "updraft/boot_net/DnsmasqRunner.h"
#include "updraft/boot_net/Problem.h"
#include "updraft/io/Reactor.h"
#include "updraft/ipc/Server.h"

#include <chrono>
#include <functional>
#include <memory>
#include <string>

namespace updraft::boot_helper
{

// The service: answers one agent, that of the account its config names, over a local socket (boot_net::HelperWire), and
// runs dnsmasq for it. dnsmasq runs only while that agent is connected and asked for it: when the agent goes, DHCP
// goes. Reactor's thread only.
class UPDRAFT_BOOT_HELPER_EXPORT BootHelper
{
public:
    struct Options
    {
        HelperConfig config;
        HelperPlaces places;
        boot_net::DnsmasqProgram programs = {};
        std::chrono::milliseconds pause = std::chrono::seconds(2);  // DnsmasqRunner's
        std::chrono::milliseconds settle = std::chrono::seconds(1); // likewise
        ipc::Server::PeerLookup peers = {};                         // tests
    };

    using Log = std::function<void(const std::string&)>;

    BootHelper(io::Reactor& reactor, Options options, Log log);
    ~BootHelper();
    BootHelper(const BootHelper&) = delete;
    BootHelper& operator=(const BootHelper&) = delete;

    bool start(std::string* why);

    bool serving() const { return m_runner != nullptr; }

private:
    static base::Json worded(const boot_net::Problem& p);

    ipc::Reply answer(const std::string& method, const base::Json& params);
    ipc::Reply serve(const base::Json& params);
    boot_net::Problem begin(const std::vector<boot_net::BootHost>& hosts);
    boot_net::DnsmasqRunner::Events events();
    void end(const std::string& why);

    io::Reactor& m_reactor;
    Options m_o;
    Log m_log;
    std::shared_ptr<bool> m_alive = std::make_shared<bool>(true);
    int m_run = 0; // which start of dnsmasq a late event is about
    std::unique_ptr<boot_net::DnsmasqRunner> m_runner;
    ipc::Server m_server;
};

} // namespace updraft::boot_helper
