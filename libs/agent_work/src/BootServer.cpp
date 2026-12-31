#include "updraft/agent_work/BootServer.h"

#include "updraft/agent_work/BootFiles.h"
#include "updraft/base/Crypto.h"
#include "updraft/base/Fs.h"
#include "updraft/base/Sha256.h"
#include "updraft/boot_net/Ipv4.h"
#include "updraft/fleet/Fetch.h"
#include "updraft/httpserver/HttpServer.h"
#include "updraft/httpserver/Request.h"

#include <algorithm>
#include <chrono>
#include <set>

namespace updraft::agent
{

using base::Fs;
using http::Request;
using http::ResponderPtr;
using Step = NetbootPlan::Step;

std::string BootServer::inDownloads(const std::string& dir, const std::string& name)
{
    return dir + "/" + name;
}

// Every file of the downloads folder a profile boots or installs from, the boot server's wimboot included.
std::vector<const fleet::FileRef*> BootServer::profileFiles(const NetbootConfig& c, const fleet::BootProfile& p)
{
    std::vector<const fleet::FileRef*> out
    {
        &p.kernel, &p.initrd, &p.iso, &p.agent, &p.bcd, &p.bootSdi, &p.bootWim, &p.tools
    };

    for (const fleet::FileRef& d : p.drivers)
    {
        out.push_back(&d);
    }

    if (p.windows())
    {
        out.push_back(&BootFiles::wimbootFor(c, p));
    }

    const auto matches = [](const fleet::FileRef* f)
    {
        return f->empty();
    };

    std::erase_if(out, matches);
    return out;
}

std::string BootServer::agentExtension(const fleet::BootProfile& p)
{
    const std::string& name = p.agent.name;

    return name.substr(name.find_last_of('.') + 1);
}

bool BootServer::hashMatches(const std::string& path, const std::string& sha256)
{
    const auto digest = base::Sha256::file(path);

    return digest && base::Crypto::toHex(*digest) == sha256;
}

BootServer::BootServer(io::Scheduler& scheduler, NetbootConfig config, Options options, Host host)
    : m_scheduler(scheduler),
      m_config(std::move(config)),
      m_opt(std::move(options)),
      m_host(std::move(host)),
      m_ticker(scheduler),
      m_expiry(scheduler),
      m_retry(scheduler)
{
    m_retry.setRepeating(true);

    const auto callback = [this]
    {
        retry();
    };

    m_retry.setCallback(callback);
    m_ticker.setRepeating(true);

    const auto onTick = [this]
    {
        if (m_chunks)
        {
            m_chunks->tick();
        }
    };

    m_ticker.setCallback(onTick);

    const auto onLeaseExpired = [this]
    {
        onExpired();
    };

    m_expiry.setCallback(onLeaseExpired);
}

BootServer::~BootServer()
{
    *m_alive = false;

    m_link.reset();
    m_http.reset();
    m_dnsmasq.reset();

    if (m_verifier.joinable())
    {
        m_verifier.join();
    }
}

std::uint16_t BootServer::port() const
{
    return m_http ? m_http->port() : 0;
}

bool BootServer::fail(const std::string& code, const std::string& detail)
{
    const bool news = m_problem != code || m_detail != detail; // the same again at each try would fill the log

    m_problem = code;
    m_detail = detail;

    if (news && m_host.log)
    {
        m_host.log("error", "boot server: " + detail);
    }

    return false;
}

std::string BootServer::start()
{
    if (m_config.helper)
    {
        return startWithHelper();
    }

    if (setUp())
    {
        return {};
    }

    if (retryable(m_problem))
    {
        m_retry.start(m_opt.retry);
    }

    return m_problem;
}

void BootServer::retry()
{
    if (!setUp())
    {
        return;
    }

    m_retry.stop();
    m_problem.clear();
    m_detail.clear();

    if (m_host.log)
    {
        m_host.log("info", "boot server: started after an earlier problem");
    }
}

// The boot helper names the network, so nothing is served until it has answered. Later it may go and come back: HTTP
// and the plan stay.
std::string BootServer::startWithHelper()
{
#ifdef _WIN32
    fail("unsupported", "the boot server role does not run on Windows");
    return m_problem;
#endif

    if (!m_opt.reactor)
    {
        return fail("boot-helper", "this agent can't talk to the boot helper"), m_problem;
    }

    m_problem = "boot-helper";
    m_detail = "the boot helper has not answered yet";

    HelperLink::Events events;

    events.network = [this](const boot_net::BootNetwork& n)
    {
        return takeNetwork(n);
    };

    events.lease = [this](const boot_net::DhcpLease& l)
    {
        onLease(l);
    };

    events.problem = [this](const boot_net::Problem& p)
    {
        passed(p);
    };

    events.running = [this]
    {
        m_problem.clear();
        m_detail.clear();

        if (m_host.log)
        {
            m_host.log("info", "boot server: the boot helper runs dnsmasq on " + m_config.interfaceName +
                                   ", files on " + m_config.baseUrl());
        }
    };

    m_link = std::make_unique<HelperLink>(*m_opt.reactor, m_opt.helperSocket, m_opt.retry, std::move(events));
    m_link->start();
    return m_problem;
}

boot_net::Problem BootServer::takeNetwork(const boot_net::BootNetwork& network)
{
    boot_net::BootNetwork& mine = m_config;

    if (m_http && mine == network)
    {
        return {};
    }

    m_http.reset();
    mine = network;

    if (m_host.network)
    {
        m_host.network(network);
    }

    if (!checkHost() || !startHttp())
    {
        m_http.reset();
        return { m_problem, m_detail };
    }

    return {};
}

// The checks, the files dnsmasq reads, the HTTP server, then dnsmasq; on a problem nothing is left running that this
// started. HTTP that runs already stays, so that a machine in the middle of a download keeps it while dnsmasq is tried
// again.
bool BootServer::setUp()
{
    const bool dhcp = m_config.runsDnsmasq() && m_opt.runDnsmasq;
    const bool serving = m_http != nullptr;

    m_dnsmasq = makeRunner();

    if (checkHost() && passed(m_dnsmasq->prepare(hosts())) && (serving || startHttp()) &&
        (!dhcp || passed(m_dnsmasq->run())))
    {
        if (dhcp && m_host.log)
        {
            m_host.log("info",
                       "boot server: dnsmasq on " + m_config.interfaceName + ", files on " + m_config.baseUrl());
        }

        if (const std::string warning = boot_net::DnsmasqProgram().warning(m_config.dnsmasq);
            dhcp && !warning.empty() && m_host.log)
        {
            m_host.log("warn", "boot server: " + warning + " (sudo updraftd protect-dnsmasq)");
        }

        return true;
    }

    if (!serving)
    {
        m_http.reset();
    }

    m_dnsmasq.reset();
    return false;
}

std::unique_ptr<boot_net::DnsmasqRunner> BootServer::makeRunner()
{
    const auto post = [this, alive = m_alive](std::function<void()> what)
    {
        auto path = [alive, what = std::move(what)]
        {
            if (*alive)
            {
                what();
            }
        };

        m_scheduler.post(std::move(path));
    };

    boot_net::DnsmasqRunner::Events events;

    events.lease = [this, post](const boot_net::DhcpLease& l)
    {
        auto path = [this, l]
        {
            onLease(l);
        };

        post(std::move(path));
    };

    events.gaveUp = [this, post](const boot_net::Problem& p)
    {
        auto path = [this, p]
        {
            passed(p);
            m_retry.start(m_opt.retry);
        };

        post(std::move(path));
    };

    return std::make_unique<boot_net::DnsmasqRunner>(
        boot_net::DnsmasqRunner::Options
        {
            m_config,
            m_config.workDir,
            m_opt.downloadsDir,
            m_config.dnsmasq,
            {},
            m_opt.dnsmasqPause
        },
        std::move(events));
}

std::vector<boot_net::BootHost> BootServer::hosts() const
{
    std::vector<boot_net::BootHost> out;

    if (!m_plan)
    {
        return out;
    }

    for (const fleet::BootProfile& p : m_plan->netboot.profiles)
    {
        out.push_back({ p.mac, p.hostname });
    }

    return out;
}

bool BootServer::checkHost()
{
#ifdef _WIN32
    return fail("unsupported", "the boot server role does not run on Windows");
#endif

    const bool dhcp = m_config.runsDnsmasq();
    if (dhcp && m_opt.scope != base::AppPaths::Scope::System && m_opt.runDnsmasq)
    {
        return fail("needs-system", "a DHCP server needs the system agent (ports 67 and 69)");
    }

    if (!boot_net::Ipv4::onInterface(m_config.interfaceName, m_config.address))
    {
        return fail("interface", m_config.interfaceName + " does not carry " + m_config.address);
    }

    return true;
}

bool BootServer::startHttp()
{
    http::HttpServer::Options ho;
    ho.bindAddress = m_config.address;
    ho.port = std::uint16_t(m_config.httpPort);

    auto onRequest = [this, alive = m_alive](const ResponderPtr& r, const Request& q)
    {
        auto path = [this, alive, r, q]
        {
            if (*alive)
            {
                route(r, q);
            }
        };

        m_scheduler.post(std::move(path));
    };

    m_http = std::make_unique<http::HttpServer>(ho, std::move(onRequest));

    std::string err;

    if (m_http->start(&err))
    {
        return true;
    }

    return fail("port", "cannot serve on " + m_config.address + ":" + std::to_string(m_config.httpPort) + ": " + err);
}

std::string BootServer::refusal(const fleet::Netboot& netboot) const
{
    if (!m_problem.empty())
    {
        return m_problem;
    }

    for (const fleet::BootProfile& profile : netboot.profiles)
    {
        if (std::string why = profileRefusal(profile); !why.empty())
        {
            return why;
        }
    }

    const auto bringsAgent = [](const fleet::BootProfile& profile)
    {
        return !profile.agent.empty();
    };

    const bool agents = std::ranges::any_of(netboot.profiles, bringsAgent);
    if (agents && !m_config.agentConfig.isObject())
    {
        return "agent-config";
    }

    return {};
}

std::string BootServer::profileRefusal(const fleet::BootProfile& profile) const
{
    if (profile.windows() && (!m_config.windows.configured() || BootFiles::wimbootFor(m_config, profile).empty()))
    {
        return "windows-source";
    }

    for (const fleet::FileRef* file : profileFiles(m_config, profile))
    {
        if (!Fs::existsAny(inDownloads(m_opt.downloadsDir, file->name)))
        {
            return "file";
        }
    }

    return {};
}

void BootServer::setPlan(const std::string& commandId, base::TimePoint expires, const fleet::Netboot& netboot)
{
    if (m_plan)
    {
        line("replaced by command " + commandId);
        finishPlan("failed", "replaced",
                   "a newer netboot command replaced it before " + std::to_string(m_plan->unfinished().size()) +
                       " machine(s) finished");
    }

    begin(NetbootPlan::make(commandId, expires, netboot), false);
}

void BootServer::resume(NetbootPlan plan)
{
    begin(std::move(plan), true);
}

void BootServer::begin(NetbootPlan plan, bool resumed)
{
    ++m_generation;
    m_plan = std::move(plan);
    m_plan->verified = false;
    m_chunkOptions = std::make_unique<ScriptRunner::Options>();
    m_chunkOptions->maxOutput = m_opt.maxOutput;
    m_chunkOptions->lastSeq = m_plan->seq;

    m_chunkOptions->onChunk = [this, id = m_plan->commandId](ScriptChunk c)
    {
        if (m_plan && m_plan->commandId == id)
        {
            m_plan->seq = c.seq;
        }

        if (m_host.chunk)
        {
            m_host.chunk(id, c);
        }

        save();
    };

    m_chunks = std::make_unique<OutputChunker>(*m_chunkOptions);
    m_ticker.start(std::chrono::milliseconds(1000));
    writeHosts();
    save();

    if (!m_problem.empty() && !retryable(m_problem))
    {
        line("the boot server cannot run here: " + m_detail);
        return finishPlan("failed", m_problem, m_detail);
    }

    const std::size_t n = m_plan->netboot.profiles.size();

    if (n == 0)
    {
        line("boot profiles cleared: every machine boots its local disk");
        return finishPlan("applied", "", "");
    }

    std::string names;

    for (const auto& p : m_plan->netboot.profiles)
    {
        names += (names.empty() ? "" : ", ") + p.hostname;
    }

    line(std::string(resumed ? "resumed after a restart: " : "") + std::to_string(n) +
         " machine(s) to install: " + names + "; checking their files");

    const auto left = m_plan->expires - base::Time::now();

    if (left <= std::chrono::seconds(0))
    {
        return onExpired();
    }

    m_expiry.start(std::chrono::duration_cast<std::chrono::milliseconds>(left));
    verify();
}

std::vector<std::pair<std::string, fleet::FileRef>> BootServer::filesToCheck() const
{
    std::vector<std::pair<std::string, fleet::FileRef>> files;
    std::set<std::string> seen;

    const auto addOnce = [&files, &seen](const std::string& host, const fleet::FileRef& file)
    {
        if (seen.insert(file.name + file.sha256).second)
        {
            files.emplace_back(host, file);
        }
    };

    for (const auto& profile : m_plan->netboot.profiles)
    {
        for (const fleet::FileRef* file : profileFiles(m_config, profile))
        {
            addOnce(profile.hostname, *file);
        }
    }

    return files;
}

// Each file a profile names is hashed off the scheduler thread; until all match, its machines boot locally.
void BootServer::verify()
{
    if (m_verifier.joinable())
    {
        m_verifier.join();
    }

    auto work = [this, files = filesToCheck(), dir = m_opt.downloadsDir, generation = m_generation, alive = m_alive]
    {
        std::string failure;

        for (const auto& [host, file] : files)
        {
            if (failure.empty() && !hashMatches(inDownloads(dir, file.name), file.sha256))
            {
                failure = host + ": " + file.name + " is missing or does not match its hash";
            }
        }

        auto report = [this, alive, generation, failure]
        {
            if (*alive)
            {
                onVerified(generation, failure);
            }
        };

        m_scheduler.post(std::move(report));
    };

    m_verifier = std::thread(std::move(work));
}

void BootServer::onVerified(std::uint64_t generation, std::string failure)
{
    if (generation != m_generation || !m_plan)
    {
        return;
    }

    if (!failure.empty())
    {
        line(failure);
        return finishPlan("failed", "file", failure);
    }

    m_plan->verified = true;

    std::size_t waiting = 0;

    for (std::size_t i = 0; i < m_plan->steps.size(); ++i)
    {
        waiting += m_plan->bootsInstaller(int(i), base::Time::now()) ? 1 : 0;
    }

    line("files checked; " + std::to_string(waiting) + " machine(s) install at their next network boot");

    if (m_plan->finished())
    {
        finishPlan("applied", "", "");
    }
}

void BootServer::onExpired()
{
    if (!m_plan)
    {
        return;
    }

    for (std::size_t i = 0; i < m_plan->steps.size(); ++i)
    {
        if (m_plan->steps[i] != Step::Done)
        {
            advance(int(i), Step::TimedOut, "no word from its installer before the command expired");
        }
    }

    std::string names;

    for (const std::string& h : m_plan->unfinished())
    {
        names += (names.empty() ? "" : ", ") + h;
    }

    if (!m_problem.empty())
    {
        line("the boot server was not running: " + m_detail);
    }

    finishPlan("failed", m_problem.empty() ? "timeout" : m_problem, "unfinished: " + names);
}

void BootServer::finishPlan(const std::string& outcome, const std::string& code, const std::string& detail)
{
    if (!m_plan)
    {
        return;
    }

    const std::string id = m_plan->commandId;

    m_chunks->finish();
    m_ticker.stop();
    m_expiry.stop();
    ++m_generation;
    m_plan.reset();
    save();
    writeHosts();

    if (m_host.result)
    {
        m_host.result(id, outcome, code, detail);
    }
}

void BootServer::route(const ResponderPtr& r, const Request& q)
{
    const std::string& path = q.path;

    const auto segment = [&](std::string_view prefix)
    {
        return path.substr(prefix.size());
    };

    if (path == "/proxmox" && q.method == "POST")
    {
        return serveProxmox(r, q);
    }

    if (q.method != "GET" && q.method != "HEAD" && !(q.method == "POST" && path.starts_with("/done/")))
    {
        return r->send(405, "method not allowed\n");
    }

    if (path == "/pxe.ipxe")
    {
        return r->send(200, BootFiles::networkScript(m_config), { { "Content-Type", "text/plain" } });
    }

    if (path == "/boot.ipxe")
    {
        return r->send(200, BootFiles::chainScript(m_config), { { "Content-Type", "text/plain" } });
    }

    if (path.starts_with("/boot/") && path.ends_with(".ipxe"))
    {
        return serveBoot(r, BootFiles::macFromHyphens(path.substr(6, path.size() - 11)));
    }

    if (path.starts_with("/f/"))
    {
        return serveFile(r, q, segment("/f/"));
    }

    if (path.starts_with("/c/"))
    {
        const std::string rest = segment("/c/");
        const std::size_t slash = rest.find('/');
        if (slash != std::string::npos)
        {
            return serveConfig(r, q, rest.substr(0, slash), rest.substr(slash + 1));
        }
    }

    if (path.starts_with("/done/"))
    {
        return markDone(r, segment("/done/"));
    }

    r->send(404, "not found\n");
}

void BootServer::serveBoot(const ResponderPtr& r, const std::string& mac)
{
    const NetbootPlan* netbootPlan = plan();

    const int i = netbootPlan ? netbootPlan->indexOfMac(mac) : -1;
    if (netbootPlan && netbootPlan->bootsInstaller(i, base::Time::now()))
    {
        advance(i, Step::Booted, "network boot: installing");
    }

    r->send(200, BootFiles::bootScript(m_config, netbootPlan, mac, base::Time::now()),
            { { "Content-Type", "text/plain" } });
}

bool BootServer::fileAllowed(const std::string& name) const
{
    if (!fleet::Fetch::validName(name))
    {
        return false;
    }

    if (name == m_config.ipxeBios.name || name == m_config.ipxeEfi.name || name == m_config.ipxeArm64.name)
    {
        return true;
    }

    if (!m_plan || !m_plan->verified)
    {
        return false;
    }

    const auto matches = [&](const fleet::BootProfile& p)
    {
        const auto files = profileFiles(m_config, p);

        const auto isTaken = [&](const fleet::FileRef* f)
        {
            return f->name == name && f != &p.agent;
        };

        return std::ranges::any_of(files, isTaken);
    };

    return std::ranges::any_of(m_plan->netboot.profiles, matches);
}

void BootServer::serveFile(const ResponderPtr& r, const Request& q, const std::string& name)
{
    if (!fileAllowed(name))
    {
        return r->send(404, "not found\n");
    }

    r->sendFile(inDownloads(m_opt.downloadsDir, name), q, { { "Content-Type", "application/octet-stream" } });
}

void BootServer::serveConfig(const ResponderPtr& r, const Request& q, const std::string& token, const std::string& name)
{
    const int i = m_plan ? m_plan->indexOfToken(token) : -1;

    if (i < 0 || !m_plan->verified || m_plan->steps[std::size_t(i)] == Step::TimedOut)
    {
        return r->send(404, "not found\n");
    }

    const fleet::BootProfile& profile = m_plan->netboot.profiles[std::size_t(i)];

    if (name.starts_with("agent."))
    {
        return serveAgent(r, q, i, name);
    }

    const auto body = BootFiles::answerFile(m_config, profile, token, name);

    if (!body)
    {
        return r->send(404, "not found\n");
    }

    if (name != "meta-data")
    {
        advance(i, Step::Config, "the installer fetched " + name);
    }

    r->send(200, *body, { { "Content-Type", "text/plain; charset=utf-8" } });
}

// Proxmox's installer asks at the one address its ISO was prepared with, so the profile is found by the machine's MAC.
void BootServer::serveProxmox(const ResponderPtr& r, const Request& q)
{
    for (const std::string& mac : BootFiles::proxmoxMacs(q.body))
    {
        const int i = m_plan ? m_plan->indexOfMac(mac) : -1;

        if (i < 0 || !m_plan->installs(i, base::Time::now()) || !m_plan->netboot.profiles[std::size_t(i)].proxmox())
        {
            continue;
        }

        return serveConfig(r, q, m_plan->tokens[std::size_t(i)], "answer.toml");
    }

    r->send(404, "not found\n");
}

// The profile's agent and its config, only under its own token: the config may hold a code that machines join with.
void BootServer::serveAgent(const ResponderPtr& r, const Request& q, int i, const std::string& name)
{
    const fleet::BootProfile& profile = m_plan->netboot.profiles[std::size_t(i)];

    if (profile.agent.empty() || !m_config.agentConfig.isObject())
    {
        return r->send(404, "not found\n");
    }

    const std::string ext = agentExtension(profile);

    if (name == "agent.json")
    {
        line(who(i) + ": the installer fetched the agent's config");
        return r->send(200, BootFiles::agentConfigFile(m_config, profile), { { "Content-Type", "application/json" } });
    }

    if (name != "agent." + ext)
    {
        return r->send(404, "not found\n");
    }

    line(who(i) + ": installing the Updraft agent");
    r->sendFile(inDownloads(m_opt.downloadsDir, profile.agent.name), q,
                { { "Content-Type", "application/octet-stream" } });
}

void BootServer::markDone(const ResponderPtr& r, const std::string& token)
{
    const int i = m_plan ? m_plan->indexOfToken(token) : -1;

    if (i < 0 || m_plan->steps[std::size_t(i)] == Step::TimedOut)
    {
        return r->send(404, "not found\n");
    }

    advance(i, Step::Done, "the installer reports it finished; it boots its local disk from now on");
    r->send(200, "ok\n", { { "Content-Type", "text/plain" } });

    if (m_plan->finished())
    {
        line("every machine finished");
        finishPlan("applied", "", "");
    }
}

void BootServer::onLease(const boot_net::DhcpLease& lease)
{
    const int i = m_plan ? m_plan->indexOfMac(lease.mac) : -1;

    if (i < 0 || !m_plan->installs(i, base::Time::now()) || m_plan->steps[std::size_t(i)] != Step::Waiting)
    {
        return;
    }

    line(who(i) + ": got an address from DHCP" + (m_config.reportClients ? " (" + lease.address + ")" : std::string()));
}

// A profile only moves forward, and a finished or timed-out one stays as it is.
void BootServer::advance(int index, Step step, const std::string& text)
{
    Step& now = m_plan->steps[std::size_t(index)];

    if (now == Step::Done || now == Step::TimedOut || int(step) <= int(now))
    {
        return;
    }

    now = step;
    line(who(index) + ": " + text);
    save();
}

std::string BootServer::who(int index) const
{
    const fleet::BootProfile& profile = m_plan->netboot.profiles[std::size_t(index)];

    return m_config.reportClients ? profile.hostname + " (" + profile.mac + ")" : profile.hostname;
}

void BootServer::line(const std::string& text)
{
    if (m_chunks)
    {
        m_chunks->add("out", base::Time::toIso(base::Time::now()) + "  " + text + "\n");
    }
}

void BootServer::save()
{
    if (m_host.save)
    {
        m_host.save(m_plan ? m_plan->toJson().dump() : std::string());
    }
}

void BootServer::writeHosts()
{
    if (m_link)
    {
        m_link->setHosts(hosts());
    }

    if (m_config.runsDnsmasq() && m_dnsmasq)
    {
        m_dnsmasq->setHosts(hosts());
    }
}

} // namespace updraft::agent
