#include "updraft/agent/BootServer.h"

#include "updraft/agent/PackageRunner.h"
#include "updraft/base/Crypto.h"
#include "updraft/base/Fs.h"
#include "updraft/base/Process.h"
#include "updraft/base/TrustedPath.h"
#include "updraft/httpserver/HttpServer.h"

#include <algorithm>
#include <chrono>
#include <climits>
#include <filesystem>
#include <mutex>
#include <set>

#ifndef _WIN32
#include <csignal>
#endif

namespace updraft::agent {

using base::Fs;
using http::Request;
using http::ResponderPtr;
using Step = NetbootPlan::Step;
namespace fs = std::filesystem;

namespace {

std::string inDownloads(const std::string &dir, const std::string &name) { return dir + "/" + name; }

// Every file of the downloads folder a profile boots or installs from, the boot server's wimboot included.
std::vector<const fleet::FileRef *> profileFiles(const NetbootConfig &c, const fleet::BootProfile &p)
{
    std::vector<const fleet::FileRef *> out{&p.kernel, &p.initrd, &p.iso, &p.agent, &p.bcd, &p.bootSdi, &p.bootWim, &p.tools};
    for (const fleet::FileRef &d : p.drivers) out.push_back(&d);
    if (p.windows()) out.push_back(&BootFiles::wimbootFor(c, p));
    std::erase_if(out, [](const fleet::FileRef *f) { return f->empty(); });
    return out;
}

std::string agentExtension(const fleet::BootProfile &p)
{
    const std::string &n = p.agent.name;
    return n.substr(n.find_last_of('.') + 1);
}

bool hashMatches(const std::string &path, const std::string &sha256)
{
    const auto digest = base::Sha256::file(path);
    return digest && base::Crypto::toHex(*digest) == sha256;
}

// Where package managers put dnsmasq, when the owner does not name it. Homebrew's folder belongs to a person, who could put anything there: an
// agent that runs as root starts it only when the owner of the machine names it.
std::string findDnsmasq(const std::string &configured)
{
    if (!configured.empty()) return Fs::existsAny(configured) ? configured : std::string();
    for (const char *p : {"/usr/sbin/dnsmasq", "/sbin/dnsmasq", "/usr/local/sbin/dnsmasq", "/opt/homebrew/sbin/dnsmasq"})
        if (Fs::existsAny(p) && (!PackageRunner::isRoot() || base::TrustedPath::onlyAdministratorsChange(p))) return p;
    return {};
}

} // namespace

// dnsmasq in the foreground on a thread of its own, its log read line by line. When it stops by itself it is started
// again after a pause; after five stops within five minutes it is given up and the owner is told.
class DnsmasqSupervisor {
public:
    using Clock = std::chrono::steady_clock;
    DnsmasqSupervisor(std::string program, std::string conf, std::function<void(std::string)> onLine, std::function<void(std::string)> onGiveUp)
        : m_program(std::move(program)), m_conf(std::move(conf)), m_onLine(std::move(onLine)), m_onGiveUp(std::move(onGiveUp)) {}
    ~DnsmasqSupervisor()
    {
        m_stop = true;
        if (m_thread.joinable()) m_thread.join();
    }
    void start() { m_thread = std::thread([this] { loop(); }); }
    void reload()   // dnsmasq reads its hosts file again on SIGHUP
    {
#ifndef _WIN32
        if (const std::int64_t pid = m_pid.load(); pid > 0) ::kill(pid_t(pid), SIGHUP);
#endif
    }

private:
    void loop()
    {
        std::vector<Clock::time_point> stops;
        while (!m_stop) {
            const auto outcome = runOnce();
            if (m_stop) return;
            stops.push_back(Clock::now());
            std::erase_if(stops, [](Clock::time_point t) { return Clock::now() - t > std::chrono::minutes(5); });
            if (stops.size() >= 5) return m_onGiveUp("dnsmasq stopped five times in five minutes: " + outcome);
            for (int i = 0; i < 20 * int(stops.size()) && !m_stop; ++i) std::this_thread::sleep_for(std::chrono::milliseconds(100));
        }
    }

    std::string runOnce()
    {
        std::string pending;
        base::Process::Options o;
        o.timeoutMs = INT_MAX;
        o.cancelled = [this] { return m_stop.load(); };
        o.onStarted = [this](std::int64_t pid) { m_pid = pid; };
        o.onOutput = [&](std::string_view data) {
            pending.append(data);
            for (std::size_t nl = pending.find('\n'); nl != std::string::npos; nl = pending.find('\n')) {
                m_onLine(pending.substr(0, nl));
                pending.erase(0, nl + 1);
            }
        };
        const auto r = base::Process::run(m_program, {"--keep-in-foreground", "--conf-file=" + m_conf}, o);
        m_pid = 0;
        return r.started ? "exit code " + std::to_string(r.exitCode) : r.error;
    }

    std::string m_program, m_conf;
    std::function<void(std::string)> m_onLine, m_onGiveUp;
    std::atomic<bool> m_stop{false};
    std::atomic<std::int64_t> m_pid{0};
    std::thread m_thread;
};

BootServer::BootServer(io::Scheduler &scheduler, NetbootConfig config, Options options, Host host)
    : m_scheduler(scheduler), m_config(std::move(config)), m_opt(std::move(options)), m_host(std::move(host)), m_ticker(scheduler),
      m_expiry(scheduler), m_retry(scheduler)
{
    m_retry.setRepeating(true);
    m_retry.setCallback([this] { retry(); });
    m_ticker.setRepeating(true);
    m_ticker.setCallback([this] { if (m_chunks) m_chunks->tick(); });
    m_expiry.setCallback([this] { onExpired(); });
}

BootServer::~BootServer()
{
    *m_alive = false;
    m_http.reset();
    m_dnsmasq.reset();
    if (m_verifier.joinable()) m_verifier.join();
}

std::uint16_t BootServer::port() const { return m_http ? m_http->port() : 0; }

bool BootServer::fail(const std::string &code, const std::string &detail)
{
    m_problem = code;
    m_detail = detail;
    if (m_host.log) m_host.log("error", "boot server: " + detail);
    return false;
}

std::string BootServer::start()
{
    if (setUp()) return {};
    if (retryable(m_problem)) m_retry.start(std::chrono::seconds(kRetrySec));
    return m_problem;
}

void BootServer::retry()
{
    if (!setUp()) return;
    m_retry.stop();
    m_problem.clear();
    m_detail.clear();
    if (m_host.log) m_host.log("info", "boot server: started after an earlier problem");
}

// The checks, the files dnsmasq reads, the HTTP server, then dnsmasq; on a problem nothing is left running.
bool BootServer::setUp()
{
    const std::string conf = m_config.workDir + "/dnsmasq.conf";
    const bool dhcp = m_config.runsDnsmasq() && m_opt.runDnsmasq;
    if (checkHost() && writeFiles(conf) && startHttp() && (!dhcp || startDnsmasq(conf))) return true;
    m_http.reset();
    m_dnsmasq.reset();
    return false;
}

bool BootServer::checkHost()
{
#ifdef _WIN32
    return fail("unsupported", "the boot server role does not run on Windows");
#endif
    const bool dhcp = m_config.runsDnsmasq();
    if (dhcp && m_opt.scope != base::AppPaths::Scope::System && m_opt.runDnsmasq)
        return fail("needs-system", "a DHCP server needs the system agent (ports 67 and 69)");
    if (!Ipv4::onInterface(m_config.interfaceName, m_config.address))
        return fail("interface", m_config.interfaceName + " does not carry " + m_config.address);
    return true;
}

bool BootServer::publish(const std::string &path, std::string_view text)
{
    if (!Fs::writeFileAtomic(path, text, Fs::Access::KeepOrShared)) return false;
    std::error_code ec;
    fs::permissions(Fs::path(path), fs::perms::owner_read | fs::perms::owner_write | fs::perms::group_read | fs::perms::others_read,
                    fs::perm_options::replace, ec);
    return !ec;
}

// dnsmasq's folder: its config, an empty hosts file, and the pinned iPXE binaries for TFTP; all world-readable.
bool BootServer::writeFiles(const std::string &conf)
{
    std::string err;
    const std::string tftp = m_config.workDir + "/tftp";
    if (!Fs::makeDirs(tftp, &err)) return fail("io", "cannot create " + tftp + ": " + err);
    std::error_code ec;
    for (const std::string &d : {m_config.workDir, tftp}) fs::permissions(Fs::path(d), fs::perms(0755), fs::perm_options::replace, ec);
    for (const auto &[pin, as] : {std::pair{m_config.ipxeBios, "undionly.kpxe"}, std::pair{m_config.ipxeEfi, "ipxe.efi"},
                                  std::pair{m_config.ipxeArm64, "ipxe-arm64.efi"}}) {
        if (pin.empty()) continue;
        const std::string from = inDownloads(m_opt.downloadsDir, pin.name);
        const auto bytes = hashMatches(from, pin.sha256) ? Fs::readFile(from, 16 * 1024 * 1024) : std::nullopt;
        if (!bytes) return fail("file", pin.name + " is not in the downloads folder or does not match its hash");
        if (!publish(tftp + "/" + as, *bytes)) return fail("io", "cannot copy " + pin.name + " for TFTP");
    }
    const BootFiles::Paths paths{m_config.workDir + "/hosts", tftp, m_config.workDir + "/dnsmasq.leases", m_config.workDir + "/dnsmasq.pid"};
    if (!publish(paths.hostsFile, m_plan ? BootFiles::hostsFile(m_plan->netboot) : std::string()) ||
        !publish(conf, BootFiles::dnsmasqConfig(m_config, paths)))
        return fail("io", "cannot write dnsmasq's files in " + m_config.workDir);
    return true;
}

bool BootServer::startHttp()
{
    http::HttpServer::Options ho;
    ho.bindAddress = m_config.address;
    ho.port = std::uint16_t(m_config.httpPort);
    m_http = std::make_unique<http::HttpServer>(ho, [this, alive = m_alive](const ResponderPtr &r, const Request &q) {
        m_scheduler.post([this, alive, r, q] { if (*alive) route(r, q); });
    });
    std::string err;
    if (m_http->start(&err)) return true;
    return fail("port", "cannot serve on " + m_config.address + ":" + std::to_string(m_config.httpPort) + ": " + err);
}

bool BootServer::startDnsmasq(const std::string &conf)
{
    const std::string program = findDnsmasq(m_config.dnsmasq);
    if (program.empty()) return fail("dnsmasq", "dnsmasq is not installed, not where netboot.dnsmasq says, or in a folder other people can change (then name it in netboot.dnsmasq)");
    base::Process::Options test;
    test.timeoutMs = 30000;
    const auto checked = base::Process::run(program, {"--test", "--conf-file=" + conf}, test);
    if (!checked.ok()) return fail("dnsmasq", "dnsmasq refused its config: " + checked.output + checked.error);
    const auto alive = m_alive;
    m_dnsmasq = std::make_unique<DnsmasqSupervisor>(program, conf,
        [this, alive](std::string l) { m_scheduler.post([this, alive, l] { if (!*alive) return; if (auto lease = BootFiles::leaseFromLog(l)) onLease(*lease); }); },
        [this, alive](std::string why) { m_scheduler.post([this, alive, why] { if (*alive) fail("dnsmasq", why); }); });
    m_dnsmasq->start();
    if (m_host.log) m_host.log("info", "boot server: dnsmasq on " + m_config.interfaceName + ", files on " + BootFiles::baseUrl(m_config));
    return true;
}

std::string BootServer::refusal(const fleet::Netboot &netboot) const
{
    if (!m_problem.empty()) return m_problem;
    for (const fleet::BootProfile &p : netboot.profiles) {
        if (p.windows() && (!m_config.windows.configured() || BootFiles::wimbootFor(m_config, p).empty())) return "windows-source";
        for (const fleet::FileRef *f : profileFiles(m_config, p))
            if (!Fs::existsAny(inDownloads(m_opt.downloadsDir, f->name))) return "file";
    }
    const bool agents = std::any_of(netboot.profiles.begin(), netboot.profiles.end(), [](const fleet::BootProfile &p) { return !p.agent.empty(); });
    if (agents && !m_config.agentConfig.isObject()) return "agent-config";
    return {};
}

void BootServer::setPlan(const std::string &commandId, base::TimePoint expires, const fleet::Netboot &netboot)
{
    if (m_plan) {
        line("replaced by command " + commandId);
        finishPlan("failed", "replaced", "a newer netboot command replaced it before " + std::to_string(m_plan->unfinished().size()) + " machine(s) finished");
    }
    begin(NetbootPlan::make(commandId, expires, netboot), false);
}

void BootServer::resume(NetbootPlan plan) { begin(std::move(plan), true); }

void BootServer::begin(NetbootPlan plan, bool resumed)
{
    ++m_generation;
    m_plan = std::move(plan);
    m_plan->verified = false;
    m_chunkOptions = std::make_unique<ScriptRunner::Options>();
    m_chunkOptions->maxOutput = m_opt.maxOutput;
    m_chunkOptions->lastSeq = m_plan->seq;
    m_chunkOptions->onChunk = [this, id = m_plan->commandId](ScriptChunk c) {
        if (m_plan && m_plan->commandId == id) m_plan->seq = c.seq;
        if (m_host.chunk) m_host.chunk(id, c);
        save();
    };
    m_chunks = std::make_unique<OutputChunker>(*m_chunkOptions);
    m_ticker.start(std::chrono::milliseconds(1000));
    writeHosts();
    save();
    if (!m_problem.empty() && !retryable(m_problem)) {
        line("the boot server cannot run here: " + m_detail);
        return finishPlan("failed", m_problem, m_detail);
    }
    const std::size_t n = m_plan->netboot.profiles.size();
    if (n == 0) {
        line("boot profiles cleared: every machine boots its local disk");
        return finishPlan("applied", "", "");
    }
    std::string names;
    for (const auto &p : m_plan->netboot.profiles) names += (names.empty() ? "" : ", ") + p.hostname;
    line(std::string(resumed ? "resumed after a restart: " : "") + std::to_string(n) + " machine(s) to install: " + names + "; checking their files");
    const auto left = m_plan->expires - base::Time::now();
    if (left <= std::chrono::seconds(0)) return onExpired();
    m_expiry.start(std::chrono::duration_cast<std::chrono::milliseconds>(left));
    verify();
}

// Each file a profile names is hashed off the scheduler thread; until all match, its machines boot locally.
void BootServer::verify()
{
    if (m_verifier.joinable()) m_verifier.join();
    std::vector<std::pair<std::string, fleet::FileRef>> files;
    std::set<std::string> seen;
    for (const auto &p : m_plan->netboot.profiles)
        for (const fleet::FileRef *f : profileFiles(m_config, p))
            if (seen.insert(f->name + f->sha256).second) files.emplace_back(p.hostname, *f);
    m_verifier = std::thread([this, files, dir = m_opt.downloadsDir, gen = m_generation, alive = m_alive] {
        std::string failure;
        for (const auto &[host, f] : files)
            if (failure.empty() && !hashMatches(inDownloads(dir, f.name), f.sha256)) failure = host + ": " + f.name + " is missing or does not match its hash";
        m_scheduler.post([this, alive, gen, failure] { if (*alive) onVerified(gen, failure); });
    });
}

void BootServer::onVerified(std::uint64_t generation, std::string failure)
{
    if (generation != m_generation || !m_plan) return;
    if (!failure.empty()) {
        line(failure);
        return finishPlan("failed", "file", failure);
    }
    m_plan->verified = true;
    std::size_t waiting = 0;
    for (std::size_t i = 0; i < m_plan->steps.size(); ++i) waiting += m_plan->bootsInstaller(int(i), base::Time::now()) ? 1 : 0;
    line("files checked; " + std::to_string(waiting) + " machine(s) install at their next network boot");
    if (m_plan->finished()) finishPlan("applied", "", "");
}

void BootServer::onExpired()
{
    if (!m_plan) return;
    for (std::size_t i = 0; i < m_plan->steps.size(); ++i)
        if (m_plan->steps[i] != Step::Done) advance(int(i), Step::TimedOut, "no word from its installer before the command expired");
    std::string names;
    for (const std::string &h : m_plan->unfinished()) names += (names.empty() ? "" : ", ") + h;
    if (!m_problem.empty()) line("the boot server was not running: " + m_detail);
    finishPlan("failed", m_problem.empty() ? "timeout" : m_problem, "unfinished: " + names);
}

void BootServer::finishPlan(const std::string &outcome, const std::string &code, const std::string &detail)
{
    if (!m_plan) return;
    const std::string id = m_plan->commandId;
    m_chunks->finish();
    m_ticker.stop();
    m_expiry.stop();
    ++m_generation;
    m_plan.reset();
    save();
    writeHosts();
    if (m_host.result) m_host.result(id, outcome, code, detail);
}

void BootServer::route(const ResponderPtr &r, const Request &q)
{
    const std::string &path = q.path;
    const auto segment = [&](std::string_view prefix) { return path.substr(prefix.size()); };
    if (path == "/proxmox" && q.method == "POST") return serveProxmox(r, q);
    if (q.method != "GET" && q.method != "HEAD" && !(q.method == "POST" && path.starts_with("/done/"))) return r->send(405, "method not allowed\n");
    if (path == "/pxe.ipxe") return r->send(200, BootFiles::networkScript(m_config), {{"Content-Type", "text/plain"}});
    if (path == "/boot.ipxe") return r->send(200, BootFiles::chainScript(m_config), {{"Content-Type", "text/plain"}});
    if (path.starts_with("/boot/") && path.ends_with(".ipxe")) return serveBoot(r, BootFiles::macFromHyphens(path.substr(6, path.size() - 11)));
    if (path.starts_with("/f/")) return serveFile(r, q, segment("/f/"));
    if (path.starts_with("/c/")) {
        const std::string rest = segment("/c/");
        const std::size_t slash = rest.find('/');
        if (slash != std::string::npos) return serveConfig(r, q, rest.substr(0, slash), rest.substr(slash + 1));
    }
    if (path.starts_with("/done/")) return markDone(r, segment("/done/"));
    r->send(404, "not found\n");
}

void BootServer::serveBoot(const ResponderPtr &r, const std::string &mac)
{
    const NetbootPlan *p = plan();
    const int i = p ? p->indexOfMac(mac) : -1;
    if (p && p->bootsInstaller(i, base::Time::now())) advance(i, Step::Booted, "network boot: installing");
    r->send(200, BootFiles::bootScript(m_config, p, mac, base::Time::now()), {{"Content-Type", "text/plain"}});
}

bool BootServer::fileAllowed(const std::string &name) const
{
    if (!fleet::Fetch::validName(name)) return false;
    if (name == m_config.ipxeBios.name || name == m_config.ipxeEfi.name || name == m_config.ipxeArm64.name) return true;
    if (!m_plan || !m_plan->verified) return false;
    return std::any_of(m_plan->netboot.profiles.begin(), m_plan->netboot.profiles.end(), [&](const fleet::BootProfile &p) {
        const auto files = profileFiles(m_config, p);
        return std::any_of(files.begin(), files.end(), [&](const fleet::FileRef *f) { return f->name == name && f != &p.agent; });
    });
}

void BootServer::serveFile(const ResponderPtr &r, const Request &q, const std::string &name)
{
    if (!fileAllowed(name)) return r->send(404, "not found\n");
    r->sendFile(inDownloads(m_opt.downloadsDir, name), q, {{"Content-Type", "application/octet-stream"}});
}

void BootServer::serveConfig(const ResponderPtr &r, const Request &q, const std::string &token, const std::string &name)
{
    const int i = m_plan ? m_plan->indexOfToken(token) : -1;
    if (i < 0 || !m_plan->verified || m_plan->steps[std::size_t(i)] == Step::TimedOut) return r->send(404, "not found\n");
    const fleet::BootProfile &p = m_plan->netboot.profiles[std::size_t(i)];
    if (name.starts_with("agent.")) return serveAgent(r, q, i, name);
    const auto body = BootFiles::answerFile(m_config, p, token, name);
    if (!body) return r->send(404, "not found\n");
    if (name != "meta-data") advance(i, Step::Config, "the installer fetched " + name);
    r->send(200, *body, {{"Content-Type", "text/plain; charset=utf-8"}});
}

// Proxmox's installer asks at the one address its ISO was prepared with, so the profile is found by the machine's MAC.
void BootServer::serveProxmox(const ResponderPtr &r, const Request &q)
{
    for (const std::string &mac : BootFiles::proxmoxMacs(q.body)) {
        const int i = m_plan ? m_plan->indexOfMac(mac) : -1;
        if (i < 0 || !m_plan->installs(i, base::Time::now()) || !m_plan->netboot.profiles[std::size_t(i)].proxmox()) continue;
        return serveConfig(r, q, m_plan->tokens[std::size_t(i)], "answer.toml");
    }
    r->send(404, "not found\n");
}

// The profile's agent and its config, only under its own token: the config may hold a code that machines join with.
void BootServer::serveAgent(const ResponderPtr &r, const Request &q, int i, const std::string &name)
{
    const fleet::BootProfile &p = m_plan->netboot.profiles[std::size_t(i)];
    if (p.agent.empty() || !m_config.agentConfig.isObject()) return r->send(404, "not found\n");
    const std::string ext = agentExtension(p);
    if (name == "agent.json") {
        line(who(i) + ": the installer fetched the agent's config");
        return r->send(200, BootFiles::agentConfigFile(m_config, p), {{"Content-Type", "application/json"}});
    }
    if (name != "agent." + ext) return r->send(404, "not found\n");
    line(who(i) + ": installing the Updraft agent");
    r->sendFile(inDownloads(m_opt.downloadsDir, p.agent.name), q, {{"Content-Type", "application/octet-stream"}});
}

void BootServer::markDone(const ResponderPtr &r, const std::string &token)
{
    const int i = m_plan ? m_plan->indexOfToken(token) : -1;
    if (i < 0 || m_plan->steps[std::size_t(i)] == Step::TimedOut) return r->send(404, "not found\n");
    advance(i, Step::Done, "the installer reports it finished; it boots its local disk from now on");
    r->send(200, "ok\n", {{"Content-Type", "text/plain"}});
    if (m_plan->finished()) {
        line("every machine finished");
        finishPlan("applied", "", "");
    }
}

void BootServer::onLease(const DhcpLease &lease)
{
    const int i = m_plan ? m_plan->indexOfMac(lease.mac) : -1;
    if (i < 0 || !m_plan->installs(i, base::Time::now()) || m_plan->steps[std::size_t(i)] != Step::Waiting) return;
    line(who(i) + ": got an address from DHCP" + (m_config.reportClients ? " (" + lease.address + ")" : std::string()));
}

// A profile only moves forward, and a finished or timed-out one stays as it is.
void BootServer::advance(int index, Step step, const std::string &text)
{
    Step &now = m_plan->steps[std::size_t(index)];
    if (now == Step::Done || now == Step::TimedOut || int(step) <= int(now)) return;
    now = step;
    line(who(index) + ": " + text);
    save();
}

std::string BootServer::who(int index) const
{
    const fleet::BootProfile &p = m_plan->netboot.profiles[std::size_t(index)];
    return m_config.reportClients ? p.hostname + " (" + p.mac + ")" : p.hostname;
}

void BootServer::line(const std::string &text)
{
    if (m_chunks) m_chunks->add("out", base::Time::toIso(base::Time::now()) + "  " + text + "\n");
}

void BootServer::save()
{
    if (m_host.save) m_host.save(m_plan ? m_plan->toJson().dump() : std::string());
}

void BootServer::writeHosts()
{
    if (!m_config.runsDnsmasq() || m_config.workDir.empty()) return;
    publish(m_config.workDir + "/hosts", m_plan ? BootFiles::hostsFile(m_plan->netboot) : std::string());
    if (m_dnsmasq) m_dnsmasq->reload();
}

} // namespace updraft::agent
