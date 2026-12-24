#include "updraft/lite/Engine.h"

#include "updraft/base/Crypto.h"
#include "updraft/base/LocalTime.h"
#include "updraft/base/Text.h"
#include "updraft/lite/CentralSettings.h"
#include "updraft/lite/Files.h"
#include "updraft/lite/Release.h"

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <utility>

namespace updraft::lite {

using base::Text;
using base::Version;

namespace {

const Version kVersion(0, 1, 0);   // what a manifest's min_agent is compared with

class Words {
public:
    static bool has(const std::vector<std::string> &list, const std::string &item) { return std::find(list.begin(), list.end(), item) != list.end(); }
    static bool has(const std::vector<int> &list, int item) { return std::find(list.begin(), list.end(), item) != list.end(); }
};

// The silent switches an installer kit is known to take, unless the manifest names its own.
class Arguments {
public:
    static std::vector<std::string> of(const InstallerSpec &spec, const std::string &file)
    {
        std::vector<std::string> args = spec.args.empty() ? defaults(spec.type) : spec.args;
        for (std::string &a : args) a = Text::replaceAll(Text::replaceAll(a, "{file}", file), "{root}", spec.root);
        return args;
    }

private:
    static std::vector<std::string> defaults(InstallerSpec::Type type)
    {
        if (type == InstallerSpec::Type::Nsis) return {"/S"};
        if (type == InstallerSpec::Type::Inno) return {"/VERYSILENT", "/SUPPRESSMSGBOXES", "/NORESTART", "/SP-"};
        return {};
    }
};

} // namespace

Engine::Engine(Host &host, Config config, std::string folder)
    : m_host(host), m_config(std::move(config)), m_folder(std::move(folder)), m_file(host, m_folder) {}

std::string Engine::machineId() const
{
    if (!m_config.machineId.empty()) return m_config.machineId;
    return m_state.machine.empty() ? base::Crypto::sha256Hex(m_host.machineName()).substr(0, 32) : m_state.machine;
}

// All computers without a name would share one ID and be in the same part of a staged rollout. This one only has to differ.
bool Engine::nameMachine(std::string *why)
{
    if (!m_config.machineId.empty() || !m_state.machine.empty() || !m_host.machineName().empty()) return true;
    m_state.machine = base::Crypto::sha256Hex(base::Time::toIso(m_host.now()) + "/" + std::to_string(m_host.uptimeSeconds())).substr(0, 32);
    return m_file.save(m_state, why);
}

std::string Engine::when(base::TimePoint t)
{
    const base::LocalDateTime l = base::LocalTime::fromUtc(t);
    char text[40];
    std::snprintf(text, sizeof text, "%04d-%02d-%02d %02d:%02d", l.year, l.month, l.day, l.hour, l.minute);
    return text;
}

std::string Engine::clock() const { return when(m_host.now()); }

std::vector<std::pair<std::string, std::string>> Engine::facts() const
{
    std::vector<std::pair<std::string, std::string>> out{{"Updraft", kVersion.toString()}, {"Platform", platform()}, {"Machine", machineId()}, {"Updates from", m_config.updates.text()}};
    out.push_back({"Policy serial", m_state.policies.lastSerial() < 0 ? "none yet" : std::to_string(m_state.policies.lastSerial())});
    out.push_back({"Installers", m_config.external.enabled ? "allowed for " + std::to_string(m_config.external.products.size()) + " products" : "off"});
    out.push_back({"Trust file", m_trust.file() ? std::to_string(m_trust.serial()) : "none yet"});
    if (hasFleet()) {
        const State::Member &me = m_state.member;
        const SettingsKeeper keeper = SettingsKeeper::parse(m_state.settings);
        const auto sent = SettingsSchema::in(keeper.over(base::Json(base::Json::Object{})));
        const auto set = std::count_if(sent.begin(), sent.end(), [this](const auto *e) { return !SettingsSchema::locked(e->path, m_config.locks); });
        const std::size_t not_here = CentralSettings::ignored(keeper).size();
        out.push_back({"Fleet server", m_config.report.server->text() + (m_fleetTrouble.empty() ? me.joined() ? "" : ", not joined" : ": " + m_fleetTrouble)});
        if (me.joined()) out.push_back({"Key of this computer", KeyFingerprint::of(std::string_view(me.key).substr(32))});
        const std::string more = std::string(m_config.scripts.enabled ? ", scripts" : "") + (m_config.collect.enabled ? ", files" : "");
        out.push_back({"Commands", m_config.report.commands ? "yes" + more : "no"});
        if (!m_state.commands.last.empty()) out.push_back({"Last command", m_state.commands.last});
        out.push_back({"Settings by the fleet", std::to_string(set) + (not_here ? ", " + std::to_string(not_here) + " of them not possible here" : "")});
    }
    if (!m_config.locks.empty()) out.push_back({"Locked here", Text::join(m_config.locks, ", ")});
    if (!m_config.hostGroups.empty()) out.push_back({"Groups", Text::join(m_config.hostGroups, ", ")});
    return out;
}

bool Engine::open(std::string *why)
{
    if (!m_host.makeFolder(m_folder)) { *why = "Cannot create " + m_folder; return false; }
    auto state = m_file.load(why);
    if (!state) return false;
    m_state = std::move(*state);
    m_trust = Trust(m_config.rootKey);
    m_trust.restore(m_state.trust);
    const base::TimePoint started = m_host.now() - std::chrono::seconds(m_host.uptimeSeconds());
    for (auto &[name, p] : m_state.products)
        if (p.restartAsked && started > *p.restartAsked) p.restartAsked.reset();
    if (!nameMachine(why)) return false;
    if (!hasFleet()) return true;
    const auto save = [this](std::string *w) { return m_file.save(m_state, w); };
    m_membership = std::make_unique<Membership>(m_host, m_config, m_state, m_trust, scopeId(), save);
    m_commands = std::make_unique<Commands>(m_host, m_config, m_state, m_trust, scopeId(), m_folder, save);
    m_commands->interrupted();
    return true;
}

bool Engine::talk(bool takeCommands)
{
    if (!m_membership) return false;
    m_host.working("Asking the fleet server");
    const std::string trust = followTrust();       // it says which server is the fleet's
    bool news = false;
    m_fleetTrouble = m_membership->talk(about(), *m_commands, takeCommands, &news);
    if (!m_fleetTrouble.empty() && !trust.empty()) m_fleetTrouble += " (" + trust + ")";
    if (!m_config.enrolCode.empty() && m_state.member.joined()) Membership::dropCode(m_host, m_folder);   // others could read it; used twice it does no harm
    return news;
}

void Engine::obey()
{
    if (!hasOrders()) return;
    std::string why;
    m_commands->run({[this, &why] { return check(&why); }, [this](const fleet::Command &c) { return ordered(c); }});
}

// As a person here would, but for what the command says itself: the licence, and whether it waits for the publisher's time.
Commands::Outcome Engine::ordered(const fleet::Command &c)
{
    const Product *product = m_config.product(c.product);
    if (!product) return {"refused", "no-product"};
    std::string why;
    if (!c.acceptLicense.empty() && !Words::has(m_config.external.licenses, c.acceptLicense)) {
        m_config.external.licenses.push_back(c.acceptLicense);   // for this run
        m_offers.clear();
    }
    if (m_offers.empty() && !check(&why)) return {"failed", "check"};
    const Offer offer = m_offers[c.product];
    if (offer.kind == Offer::Kind::Current) {
        const auto &installed = m_state.products[c.product].installed;
        return installed && (c.version.empty() || installed->toString() == c.version) ? Commands::Outcome{"applied", ""} : Commands::Outcome{"failed", "install"};
    }
    const bool may = offer.kind == Offer::Kind::Ready || (offer.kind == Offer::Kind::Waiting && c.overrideWindow);
    if (offer.kind == Offer::Kind::Waiting && !may) return {"refused", "held"};
    if (!may || (!c.version.empty() && offer.version->toString() != c.version)) return {"failed", "install"};
    if (offer.artifact.installer->attended) return {"refused", "attended"};
    return run(*product, offer, &why) ? Commands::Outcome{"applied", ""} : Commands::Outcome{"failed", "install"};
}

// No names of people, files or computers: as the agent's reports.
base::Json Engine::about() const
{
    using base::Json;
    Json all = Json::Array{}, products = Json::Array{}, groups = Json::Array{};
    const std::string machine = scopeId();
    for (const std::string &g : m_config.hostGroups) groups.push(g);
    if (m_config.report.state) {
        Json trust = Json().set("type", "trust").set("machine", machine).set("root", KeyFingerprint::of(m_trust.root())).set("serial", m_trust.serial());
        if (m_state.policies.lastSerial() >= 0) trust.set("policy", m_state.policies.lastSerial());
        all.push(std::move(trust));
    }
    for (const Product &p : m_config.products) {
        const auto it = m_state.products.find(p.name);
        Json o = Json().set("product", p.name).set("channel", p.channel).set("install_mode", p.automatic ? "auto" : "ask").set("delivery", "vendor");
        o.set("installed", it != m_state.products.end() && it->second.installed ? it->second.installed->toString() : std::string());
        const auto offer = m_offers.find(p.name);
        const bool waits = offer != m_offers.end() && offer->second.kind == Offer::Kind::Waiting;
        if (offer != m_offers.end() && (waits || offer->second.kind == Offer::Kind::Ready))
            o.set("ready", offer->second.version->toString()).set("ready_reason", waits ? "scheduled" : offer->second.artifact.installer->attended ? "attended" : "approval");
        products.push(std::move(o));
    }
    if (m_config.report.state && products.size() > 0)
        all.push(Json().set("type", "state").set("machine", machine).set("platform", platform()).set("agent", kVersion.toString()).set("products", std::move(products)).set("host_groups", groups));
    if (m_config.report.telemetry) {
        Json facts = Json().set("agent.version", kVersion.toString()).set("agent.old_system", true);
        if (const std::string v = m_host.systemVersion(); !v.empty()) facts.set("os.version", v);
        all.push(Json().set("type", "telemetry").set("machine", machine).set("platform", platform()).set("agent", kVersion.toString()).set("check_interval_minutes", 24 * 60).set("facts", std::move(facts)).set("host_groups", groups));
    }
    return all;
}

void Engine::tellEnd(const Product &product, const Attempt &a, const std::string &from)
{
    if (!m_membership || !m_config.report.state || (a.result != Attempt::Result::Installed && a.result != Attempt::Result::Failed)) return;
    const bool ok = a.result == Attempt::Result::Installed;
    base::Json r = base::Json().set("machine", scopeId()).set("platform", platform()).set("agent", kVersion.toString()).set("product", product.name).set("from", from);
    r.set("version", a.version.toString()).set("channel", product.channel).set("kind", from.empty() ? "install" : "update").set("automatic", m_automatic);
    r.set("outcome", ok ? "succeeded" : "failed").set("rollback", false).set("ts", base::Time::toIso(a.at));
    if (!ok) r.set("error_code", "install");
    m_state.report(r.dump());
}

bool Engine::check(std::string *why)
{
    m_offers.clear();
    // Read before the trust file and checked after it: whoever replaces both puts the trust file there first.
    const auto file = Release::policy(m_host, m_config);
    if (!file) { *why = file.error().message; return false; }   // a server that is not there is not asked twice
    const std::string trust = followTrust();
    std::string signer;
    std::string bad = m_trust.verifyPolicy(file->bytes, file->signature, scopeId(), m_host.now(), &signer);
    if (!bad.empty()) { *why = m_config.policyPath + ": " + bad + (trust.empty() ? "" : " (" + trust + ")"); return false; }
    const auto policy = Policy::fromJson(file->bytes, &bad);
    if (!policy) { *why = "The policy is invalid: " + bad; return false; }
    *why = acceptPolicy(*policy, base::Crypto::sha256Hex(file->bytes), signer);
    if (!why->empty()) return false;
    for (const Product &p : m_config.products) m_offers[p.name] = offerFor(*policy, p);
    return true;
}

std::string Engine::scopeId() const
{
    return base::Crypto::sha256Hex(base::Crypto::toBase64(m_config.rootKey) + "|" + machineId()).substr(0, 32);
}

std::string Engine::followTrust()
{
    const auto file = Release::trust(m_host, m_config);
    if (!file) return m_trust.file() ? std::string() : file.error().message;   // the one known goes on being good
    Trust next = m_trust;
    std::string why;
    const std::string roots = m_trust.rootSigned(file->bytes, file->signature) ? std::string() : Release::roots(m_host, m_config);
    const auto taken = next.take(file->bytes, file->signature, &why, roots);
    if (taken == Trust::Taken::Refused) return why;
    if (taken == Trust::Taken::Same) return {};
    State state = m_state;
    state.trust = next.toJson();
    if (!m_file.save(state, &why)) return why;   // not remembered, not used
    m_state = std::move(state);
    m_trust = std::move(next);
    return {};
}

// Someone who can only put an old, still correctly signed policy in the folder gets no further than this.
std::string Engine::acceptPolicy(const Policy &policy, const std::string &sha256, const std::string &signer)
{
    const std::string serial = "Policy " + std::to_string(policy.serial);
    if (policy.serial < m_config.minPolicySerial) return serial + " is older than the " + std::to_string(m_config.minPolicySerial) + " the settings ask for";
    if (policy.expired(m_host.now())) return serial + " expired " + when(*policy.expires) + ". Is this computer's clock right?";
    using Verdict = AcceptedSerials::Verdict;
    const Verdict v = m_state.policies.judge(policy.serial, sha256, m_trust, scopeId());
    if (v == Verdict::Older) return serial + " is older than one that was already used here";
    if (v == Verdict::Conflict) return serial + " changed without a new number";
    if (v == Verdict::Same) return {};
    State next = m_state;
    next.policies.accept(signer, policy.serial, sha256);
    std::string why;
    if (!m_file.save(next, &why)) return why;
    m_state = std::move(next);
    return {};
}

Engine::Offer Engine::offerFor(const Policy &policy, const Product &product) const
{
    ResolveContext ctx{product.name, product.channel, m_host.platform(), machineId(), m_config.hostGroups, {}};
    if (const auto it = m_state.products.find(product.name); it != m_state.products.end()) ctx.installed = it->second.installed;
    const Resolution r = policy.resolve(ctx);
    using Action = Resolution::Action;
    if (r.action == Action::Blocked) return {Offer::Kind::Refused, r.target, r.reason, {}};
    if (r.action == Action::Downgrade) return {Offer::Kind::Refused, r.target, "The publisher wants " + r.target->toString() + ": going back is not supported here", {}};
    if (r.action == Action::None) return {Offer::Kind::Current, {}, ctx.installed ? std::string() : r.reason, {}};
    const auto manifest = Release::manifest(m_host, m_config, product, *r.target, [this](const Release::Signed &f) {
        return m_trust.verifyRelease(f.bytes, f.signature, scopeId(), m_host.now());
    });
    if (!manifest) return {Offer::Kind::Refused, r.target, manifest.error().message, {}};
    bool settings = false;
    if (const std::string why = refusal(*manifest, product, &settings); !why.empty()) return {Offer::Kind::Refused, r.target, why, {}, {}, settings};
    const Artifact &artifact = *manifest->artifactFor(m_host.platform());
    if (const auto at = notBefore(policy, product, *r.target)) return {Offer::Kind::Waiting, r.target, "Not before " + when(*at), artifact, manifest->notesMarkdown};
    return {Offer::Kind::Ready, r.target, {}, artifact, manifest->notesMarkdown};
}

std::string Engine::refusal(const Manifest &m, const Product &product, bool *settings) const
{
    if (m.minAgent && *m.minAgent > kVersion) return "Needs Updraft " + m.minAgent->toString();
    const Artifact *a = m.artifactFor(m_host.platform());
    if (!a) return "Not made for this system (" + m_host.platform() + ")";
    if (!a->external()) return "Only installers and scripts can run here, not Updraft packages";
    if (!a->url.empty()) return "The vendor's web address cannot be used here: publish the file itself";
    if (!Paths::validName(a->asset)) return "The file's name cannot be used here";
    if (a->installer->signer) return "The vendor's signature cannot be checked here";
    const auto it = m_state.products.find(product.name);
    if (it != m_state.products.end() && it->second.installed && !m.upgradeFrom.contains(*it->second.installed))
        return "Cannot be installed over " + it->second.installed->toString();
    const std::string system = m_host.refusal(*a->installer, Paths::extension(a->asset));
    if (!system.empty()) return system;
    const std::string owner = ownerRefusal(*a->installer, product);
    *settings = !owner.empty();
    return owner;
}

// The machine's own settings decide: a signed manifest alone never makes it run a vendor's code.
std::string Engine::ownerRefusal(const InstallerSpec &spec, const Product &product) const
{
    const auto &ext = m_config.external;
    if (!ext.enabled) return "Installers are off in the settings (external_installers.enabled)";
    if (!Words::has(ext.products, product.name)) return "Not allowed in the settings (external_installers.products)";
    if (spec.license && !Words::has(ext.licenses, spec.license->name)) return "Licence not accepted in the settings: " + spec.license->name;
    return {};
}

// When the publisher lets this machine install: the release's own time and the schedules of its groups. nullopt = now.
std::optional<base::TimePoint> Engine::notBefore(const Policy &policy, const Product &product, const Version &target) const
{
    std::vector<InstallSchedule> all;
    const ProductPolicy &pp = *policy.product(product.name);
    for (const std::string &g : m_config.hostGroups)
        if (const auto it = pp.schedules.find("host-group:" + g); it != pp.schedules.end()) all.push_back(it->second);
    if (const auto it = pp.channels.find(product.channel); it != pp.channels.end() && it->second.version == target && it->second.installAt)
        all.push_back({it->second.installAt, {}});
    const base::TimePoint now = m_host.now();
    base::TimePoint t = now;
    for (int round = 0; round < 4; ++round)   // one schedule's next time can fall outside another's: a few rounds settle it
        for (const InstallSchedule &s : all)
            if (!s.allows(t)) t = s.nextAllowed(t);
    return t > now ? std::optional<base::TimePoint>(t) : std::nullopt;
}

bool Engine::install(const std::string &name, std::string *why)
{
    const Product *product = m_config.product(name);
    if (!product) { *why = name + " is not in the settings"; return false; }
    const auto it = m_offers.find(name);
    if (it == m_offers.end()) { *why = "Not checked yet"; return false; }
    const Offer offer = it->second;
    if (offer.kind == Offer::Kind::Ready) return run(*product, offer, why);
    *why = offer.kind == Offer::Kind::Current ? name + " is up to date" : offer.reason;
    return false;
}

// A version that was tried before, however it ended, waits for a person; so does an installer that asks questions.
void Engine::installAutomatic()
{
    m_automatic = true;
    for (const Product &p : m_config.products) {
        const Offer offer = m_offers[p.name];
        if (!p.automatic || offer.kind != Offer::Kind::Ready || offer.artifact.installer->attended) continue;
        const Attempt &last = m_state.products[p.name].last;
        if (last.result != Attempt::Result::None && last.version == *offer.version) continue;
        std::string why;   // kept in the state, where status() reads it
        run(p, offer, &why);
    }
    m_automatic = false;
}

void Engine::installAll()
{
    for (const Product &p : m_config.products) {
        const Offer offer = m_offers[p.name];
        std::string why;
        if (offer.kind == Offer::Kind::Ready && !offer.artifact.installer->attended) run(p, offer, &why);
    }
}

bool Engine::remember(const Product &product, Attempt::Result result, const Version &version, const std::string &message, std::string *why)
{
    ProductState &p = m_state.products[product.name];
    const std::string from = p.installed ? p.installed->toString() : std::string();
    p.last = {result, version, m_host.now(), Charset::toUtf8(message, m_host.charset())};   // it may be the system's own words
    if (result == Attempt::Result::Installed) p.installed = version;
    if (result != Attempt::Result::Started) m_state.ended(product.name, p.last);
    tellEnd(product, p.last, from);
    return m_file.save(m_state, why);
}

std::string Engine::fetch(const Product &product, const Offer &offer, std::string *file) const
{
    const Paths paths = m_host.paths();
    const std::string work = paths.join(m_folder, "work");
    if (!m_host.makeFolder(work)) return "Cannot create " + work;
    // a short name of our own: COMMAND.COM cannot start a long one
    *file = paths.join(work, "package" + Paths::extension(offer.artifact.asset));
    m_host.remove(*file);
    m_host.working((m_config.updates.kind() == Address::Kind::Folder ? "Copying " : "Downloading ") + product.name + " " + offer.version->toString());
    std::string why;
    const Address from = Release::folder(m_config, product, *offer.version).under(offer.artifact.asset);
    return Files::copyChecked(m_host, from, *file, offer.artifact.size, offer.artifact.sha256, &why) ? std::string() : why;
}

bool Engine::run(const Product &product, const Offer &offer, std::string *why)
{
    const InstallerSpec &spec = *offer.artifact.installer;
    std::string file;
    *why = fetch(product, offer, &file);
    if (!why->empty()) {   // nothing ran, so nothing is recorded: the next check may try again
        m_offers[product.name] = {Offer::Kind::Refused, offer.version, *why, {}};
        return false;
    }
    if (!remember(product, Attempt::Result::Started, *offer.version, {}, why)) return false;   // no record, no run

    m_host.working("Installing " + product.name + " " + offer.version->toString());
    RunResult result;
    if (Files::matches(m_host, file, offer.artifact.size, offer.artifact.sha256))   // once more, right before it runs
        result = m_host.run({file, m_host.paths().join(m_folder, "work"), spec.type, Arguments::of(spec, file), spec.timeoutMinutes * 60, spec.attended, m_config.applications});
    else
        result.error = "The file changed on this computer before it could run";

    bool restart = offer.artifact.requiresReboot;
    const Attempt end = judge(spec, result, &restart);
    if (result.end == RunResult::End::Exited || result.end == RunResult::End::NotStarted) m_host.remove(file);   // else it may still be in use
    if (end.result == Attempt::Result::Installed && restart) m_state.products[product.name].restartAsked = m_host.now();
    std::string unsaved;
    const bool saved = remember(product, end.result, *offer.version, end.message, &unsaved);
    if (end.result == Attempt::Result::Installed) m_offers[product.name] = {Offer::Kind::Current, {}, {}, {}};
    *why = saved ? end.message : unsaved;
    return saved && end.result != Attempt::Result::Failed;
}

// Only an exit code the manifest lists is a success.
Attempt Engine::judge(const InstallerSpec &spec, const RunResult &r, bool *restart) const
{
    using R = Attempt::Result;
    const auto as = [](R result, std::string message) { return Attempt{result, {}, {}, std::move(message)}; };
    switch (r.end) {
    case RunResult::End::NotStarted: return as(R::Failed, r.error.empty() ? "Could not be started" : r.error);
    case RunResult::End::TimedOut: return as(R::Failed, "Not finished after " + std::to_string(spec.timeoutMinutes) + " min; parts of it may still run");
    case RunResult::End::Unknown: return as(R::Opened, "Opened: finish it in its own window");
    case RunResult::End::Exited: break;
    }
    if (spec.attended) return as(R::Opened, "Opened: finish it in its own window");
    if (Words::has(spec.rebootCodes, r.exitCode)) { *restart = true; return as(R::Installed, {}); }
    if (Words::has(spec.successCodes, r.exitCode)) return as(R::Installed, {});
    return as(R::Failed, "Ended with code " + std::to_string(r.exitCode));
}

std::vector<ProductStatus> Engine::status() const
{
    std::vector<ProductStatus> out;
    for (const Product &p : m_config.products) out.push_back(statusOf(p));
    return out;
}

ProductStatus Engine::statusOf(const Product &product) const
{
    ProductStatus s;
    s.name = product.name;
    const auto known = m_state.products.find(product.name);
    const ProductState p = known == m_state.products.end() ? ProductState{} : known->second;
    const auto found = m_offers.find(product.name);
    const Offer offer = found == m_offers.end() ? Offer{} : found->second;
    if (p.installed) s.installed = p.installed->toString();
    if (offer.version) s.available = offer.version->toString();
    s.canInstall = offer.kind == Offer::Kind::Ready;
    s.restart = p.restartAsked.has_value();
    s.notes = offer.notes;
    s.channel = product.channel;
    s.attended = s.canInstall && offer.artifact.installer->attended;
    describe(s, p, offer);
    return s;
}

// The most pressing thing first.
void Engine::describe(ProductStatus &s, const ProductState &p, const Offer &offer)
{
    using R = Attempt::Result;
    using K = ProductStatus::Kind;
    const auto say = [&s](K kind, std::string state, std::string message, std::string advice = {}) {
        s.kind = kind;
        s.state = std::move(state);
        s.message = std::move(message);
        s.advice = std::move(advice);
    };
    const bool same = !offer.version || p.last.version == *offer.version;   // an older version's trouble is over once a newer one is offered
    if (same && p.last.result == R::Started) return say(K::Failed, "Interrupted", "Interrupted: " + p.last.version.toString() + " may be half installed", "Install it again.");
    if (offer.kind == Offer::Kind::Waiting) return say(K::Waiting, "Waiting", offer.reason);
    if (offer.kind == Offer::Kind::Refused)
        return say(K::Blocked, "Blocked", offer.reason, offer.settings ? "Whoever looks after this computer can change that in config.jsn." : "Tell whoever publishes it.");
    if (same && p.last.result == R::Failed) return say(K::Failed, "Failed", "Failed: " + p.last.message, "Try again, or tell whoever publishes it.");
    if (same && p.last.result == R::Opened) return say(K::Waiting, "Opened", p.last.message);
    if (s.restart) return say(K::Restart, "Restart", "Restart to finish", "Restart this computer.");
    if (offer.kind == Offer::Kind::Ready) return say(K::Ready, "Ready", "Ready to install");
    if (offer.kind == Offer::Kind::Current && p.installed) return say(K::Current, "Up to date", "Up to date");
    if (offer.kind == Offer::Kind::Current) return say(K::Unknown, "No update", "Nothing to install: " + offer.reason);
    say(K::Unknown, "Not checked", "Not checked");
}

std::string Engine::headline(const std::vector<ProductStatus> &all)
{
    using K = ProductStatus::Kind;
    const auto count = [&all](auto what) { return int(std::count_if(all.begin(), all.end(), what)); };
    const int ready = count([](const ProductStatus &s) { return s.canInstall && s.kind == K::Ready; });
    const int trouble = count([](const ProductStatus &s) { return s.kind == K::Failed || s.kind == K::Blocked; });
    std::string out;
    if (ready > 0) out = std::to_string(ready) + (ready == 1 ? " update ready" : " updates ready");
    if (trouble > 0) out += (out.empty() ? "" : ", ") + std::to_string(trouble) + (trouble == 1 ? " needs attention" : " need attention");
    if (!out.empty()) return out;
    if (count([](const ProductStatus &s) { return s.kind == K::Restart; })) return "Restart to finish";
    if (count([](const ProductStatus &s) { return s.kind == K::Waiting; })) return "Waiting";
    return count([](const ProductStatus &s) { return s.state == "Not checked"; }) ? "Not checked yet" : "Everything is up to date";
}

} // namespace updraft::lite
