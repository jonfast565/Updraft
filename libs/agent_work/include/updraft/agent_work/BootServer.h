// +--------------------------------------------------------------------------------------------------+
// | File:        BootServer.h                                                                        |
// | Description: The boot server role (NetbootConfig): while the owner has it on, it runs dnsmasq    |
// |              for the lab network (DHCP, and TFTP for the iPXE binaries) and an HTTP server for   |
// |              iPXE scripts, kernels, initrds, ISOs and installer answer files.                    |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/agent_config/NetbootConfig.h"
#include "updraft/agent_run/OutputChunker.h"
#include "updraft/agent_run/ScriptChunk.h"
#include "updraft/agent_run/ScriptRunner.h"
#include "updraft/agent_work/Export.h"
#include "updraft/agent_work/HelperLink.h"
#include "updraft/agent_work/NetbootPlan.h"
#include "updraft/base/AppPaths.h"
#include "updraft/base/ThreadHandle.h"
#include "updraft/boot_net/DnsmasqRunner.h"
#include "updraft/boot_net/Problem.h"
#include "updraft/io/Scheduler.h"
#include "updraft/io/Timer.h"
#include "updraft/ipc/Client.h"
#include "updraft/ipc/Request.h"

#include <atomic>
#include <chrono>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace updraft::http
{

class HttpServer;
class Responder;
struct Request;

}

namespace updraft::agent
{

// The boot server role (NetbootConfig): while the owner has it on, it runs dnsmasq for the lab network (DHCP, and TFTP
// for the iPXE binaries) and an HTTP server for iPXE scripts, kernels, initrds, ISOs and installer answer files. Signed
// netboot commands set its plan: which MACs install what, once. Every other machine, and every machine once its
// installer has called back, is told to boot its local disk. Progress goes out as the command's output; the command's
// result is applied when every machine called back, failed (timeout) when the command expires first. Scheduler thread
// only.
class UPDRAFT_AGENT_WORK_EXPORT BootServer
{
public:
    struct Host
    {
        std::function<void(const std::string& commandId, const ScriptChunk&)> chunk;
        std::function<void(const std::string& commandId, const std::string& outcome, const std::string& code,
                           const std::string& detail)>
            result;
        std::function<void(const std::string& planJson)> save; // "" = no plan
        std::function<void(const std::string& level, const std::string& message)> log;
        std::function<void(const boot_net::BootNetwork&)> network = {}; // the boot helper named it
    };

    struct Options
    {
        base::AppPaths::Scope scope = base::AppPaths::Scope::System;
        std::string downloadsDir;
        std::size_t maxOutput = 1024 * 1024;
        std::chrono::milliseconds retry = std::chrono::minutes(1);
        std::chrono::milliseconds dnsmasqPause = std::chrono::seconds(2);
        io::Reactor* reactor = nullptr; // for the boot helper's socket
        std::string helperSocket = ipc::Client::bootHelperName();
        bool runDnsmasq = true; // false in tests: the routes and the plan without a DHCP server
    };

    BootServer(io::Scheduler& scheduler, NetbootConfig config, Options options, Host host);
    ~BootServer();
    BootServer(const BootServer&) = delete;
    BootServer& operator=(const BootServer&) = delete;

    // Starts serving; "" or why not: unsupported (Windows), needs-system, interface, dnsmasq, file (an iPXE pin), port,
    // io, boot-helper (it is missing, refuses, or is of another version; also until it has answered).
    // All but the first two are tried again every minute (the lab bridge may come up after the agent).
    std::string start();

    static bool retryable(const std::string& problem) { return problem != "unsupported" && problem != "needs-system"; }

    const std::string& problem() const { return m_problem; }

    const std::string& problemDetail() const { return m_detail; }

    std::uint16_t port() const;
    // Why a command with these profiles is refused now: the problem above, or file (a file it names is not in the
    // downloads folder). "" = it is taken.
    std::string refusal(const fleet::Netboot& netboot) const;
    // A new command's profiles replace the plan (the old command, if unfinished, fails as "replaced").
    void setPlan(const std::string& commandId, base::TimePoint expires, const fleet::Netboot& netboot);
    void resume(NetbootPlan plan); // after a restart: the saved plan, checked again

    const NetbootPlan* plan() const { return m_plan ? &*m_plan : nullptr; }

private:
    static std::string inDownloads(const std::string& dir, const std::string& name);
    static std::vector<const fleet::FileRef*> profileFiles(const NetbootConfig& c, const fleet::BootProfile& p);
    static std::string agentExtension(const fleet::BootProfile& p);
    static bool hashMatches(const std::string& path, const std::string& sha256);

    std::string profileRefusal(const fleet::BootProfile& profile) const;
    std::vector<std::pair<std::string, fleet::FileRef>> filesToCheck() const; // each once, with the first host of it

    void route(const std::shared_ptr<http::Responder>& r, const http::Request& q);
    void serveBoot(const std::shared_ptr<http::Responder>& r, const std::string& mac);
    void serveFile(const std::shared_ptr<http::Responder>& r, const http::Request& q, const std::string& name);
    void serveProxmox(const std::shared_ptr<http::Responder>& r, const http::Request& q);
    void serveConfig(const std::shared_ptr<http::Responder>& r, const http::Request& q, const std::string& token,
                     const std::string& name);
    void serveAgent(const std::shared_ptr<http::Responder>& r, const http::Request& q, int i, const std::string& name);
    void markDone(const std::shared_ptr<http::Responder>& r, const std::string& token);
    void onLease(const boot_net::DhcpLease& lease);
    void advance(int index, NetbootPlan::Step step, const std::string& text);
    void begin(NetbootPlan plan, bool resumed);
    void verify();
    void onVerified(std::uint64_t generation, std::string failure);
    void onExpired();
    void finishPlan(const std::string& outcome, const std::string& code, const std::string& detail);
    void line(const std::string& text);
    void save();
    void writeHosts();
    bool fileAllowed(const std::string& name) const;
    std::string who(int index) const;
    bool setUp();
    bool checkHost();
    bool startHttp();
    std::vector<boot_net::BootHost> hosts() const;
    std::unique_ptr<boot_net::DnsmasqRunner> makeRunner();
    void retry();
    std::string startWithHelper();
    boot_net::Problem takeNetwork(const boot_net::BootNetwork& network);
    bool fail(const std::string& code, const std::string& detail);

    bool passed(const boot_net::Problem& p) { return !p || fail(p.code, p.detail); }

    io::Scheduler& m_scheduler;
    NetbootConfig m_config;
    Options m_opt;
    Host m_host;
    std::string m_problem;
    std::string m_detail;
    std::unique_ptr<http::HttpServer> m_http;
    std::unique_ptr<boot_net::DnsmasqRunner> m_dnsmasq;
    std::unique_ptr<HelperLink> m_link; // instead of m_dnsmasq, when the boot helper runs it
    std::optional<NetbootPlan> m_plan;
    std::unique_ptr<ScriptRunner::Options> m_chunkOptions; // the chunker keeps a reference to it
    std::unique_ptr<OutputChunker> m_chunks;
    io::Timer m_ticker;
    io::Timer m_expiry;
    io::Timer m_retry;
    base::ThreadHandle m_verifier;
    std::uint64_t m_generation = 0;
    std::shared_ptr<bool> m_alive = std::make_shared<bool>(true);
};

} // namespace updraft::agent
