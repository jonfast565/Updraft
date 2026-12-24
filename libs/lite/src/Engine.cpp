#include "updraft/lite/Engine.h"

#include "updraft/base/Crypto.h"
#include "updraft/base/LocalTime.h"
#include "updraft/base/Text.h"
#include "updraft/lite/Files.h"
#include "updraft/lite/Release.h"
#include "updraft/lite/Setup.h"

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <utility>

namespace updraft::lite {

using base::Text;
using base::Version;

namespace {

#ifndef UPDRAFT_LITE_VERSION
#define UPDRAFT_LITE_VERSION "0.1.0"
#endif
const Version kVersion = *Version::parse(UPDRAFT_LITE_VERSION);   // what a manifest's min_agent is compared with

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
    out.push_back({"Policy serial", m_state.policySerial < 0 ? "none yet" : std::to_string(m_state.policySerial)});
    out.push_back({"Updates", m_state.paused ? "paused" : "on"});
    if (const auto proxy = m_config.updates.web() ? m_host.proxyFor(m_config.updates.server()) : std::nullopt) out.push_back({"Proxy", proxy->text()});
    out.push_back({"Installers", m_config.external.enabled ? "allowed for " + std::to_string(m_config.external.products.size()) + " products" : "off"});
    if (!m_config.hostGroups.empty()) out.push_back({"Groups", Text::join(m_config.hostGroups, ", ")});
    return out;
}

bool Engine::open(std::string *why)
{
    if (!m_host.makeFolder(m_folder)) { *why = "Cannot create " + m_folder; return false; }
    auto state = m_file.load(why);
    if (!state) return false;
    m_state = std::move(*state);
    m_keys = TrustedKeys(m_config.publicKey, {}, m_state.keys);
    const base::TimePoint started = m_host.now() - std::chrono::seconds(m_host.uptimeSeconds());
    for (auto &[name, p] : m_state.products)
        if (p.restartAsked && started > *p.restartAsked) p.restartAsked.reset();
    for (Product &p : m_config.products)
        if (const auto it = m_state.products.find(p.name); it != m_state.products.end() && !it->second.channel.empty()) p.channel = it->second.channel;
    m_host.useProxy(m_config.proxy);
    settle();
    return nameMachine(why);
}

const Version &Engine::version() { return kVersion; }

// What is installed of this client is what runs, whatever was meant to be there by now.
void Engine::settleSelf(const Product &product)
{
    ProductState &p = m_state.products[product.name];
    std::string why;
    const bool missed = p.last.result == Attempt::Result::Started || (p.last.result == Attempt::Result::Installed && p.last.version != kVersion);
    if (p.installed == kVersion && !missed) return;
    p.installed = kVersion;
    if (missed && p.last.version != kVersion) remember(product, Attempt::Result::Failed, p.last.version, "The new version did not take its place", &why);
    else remember(product, Attempt::Result::Installed, kVersion, {}, &why);
}

// The computer stopped while a package was being installed: it is as it was before, and a person decides what is next.
void Engine::settle()
{
    std::string trouble, why;
    const bool cutOff = Setup(m_host, m_folder).recover(&trouble);
    for (const Product &p : m_config.products)
        if (p.self && !m_takesOver && !cutOff) settleSelf(p);
    for (const Product &p : m_config.products) {
        if (!cutOff) return;
        const Attempt last = m_state.products[p.name].last;
        if (last.result == Attempt::Result::Started) remember(p, Attempt::Result::Failed, last.version, trouble.empty() ? "Interrupted, and put back as it was" : "Interrupted. " + trouble, &why);
    }
}

bool Engine::check(std::string *why)
{
    m_offers.clear();
    m_policy.reset();
    auto found = Release::policy(m_host, m_config, m_keys);
    std::string keys;
    if (found || found.error().kind != base::Error::Kind::Io) {   // a server that is not there is not asked twice
        const std::int64_t before = m_keys.sequence();
        keys = followKeys();
        if (m_keys.sequence() != before) found = Release::policy(m_host, m_config, m_keys);   // it may be good now, or no longer
    }
    if (!found) { *why = found.error().message + (keys.empty() ? "" : " (" + keys + ")"); return false; }
    *why = acceptPolicy(found->policy, found->sha256);
    if (!why->empty()) return false;
    m_policy = std::move(found->policy);
    for (const Product &p : m_config.products) m_offers[p.name] = offerFor(*m_policy, p);
    noteOffers();
    return true;
}

void Engine::noteOffers()
{
    State next = m_state;
    bool changed = false;
    for (const auto &[name, offer] : m_offers) {
        const bool open = offer.kind == Offer::Kind::Ready || offer.kind == Offer::Kind::Waiting;
        if (!open || next.products[name].offered == offer.version) continue;
        next.products[name].offered = offer.version;
        next.products[name].since = m_host.now();
        changed = true;
    }
    std::string why;   // not kept: the clock starts at a later check
    if (changed) save(std::move(next), &why);
}

bool Engine::save(State next, std::string *why)
{
    if (!m_file.save(next, why)) return false;
    m_state = std::move(next);
    return true;
}

// "" or why the file was not used. Having none is not worth a word: most folders don't.
std::string Engine::followKeys()
{
    std::string why;
    const auto file = Release::keys(m_host, m_config, &why);
    if (!file) return {};
    TrustedKeys next = m_keys;
    const auto result = next.adopt(*file, &why);
    if (result == TrustedKeys::Adopted::Refused) return why;
    if (result == TrustedKeys::Adopted::Same) return {};
    State state = m_state;
    state.keys = next.toJson();
    if (!save(std::move(state), &why)) return why;   // not remembered, not used
    m_keys = std::move(next);
    return {};
}

// Someone who can only put an old, still correctly signed policy in the folder gets no further than this.
std::string Engine::acceptPolicy(const Policy &policy, const std::string &sha256)
{
    const std::string serial = "Policy " + std::to_string(policy.serial);
    if (policy.serial < m_config.minPolicySerial) return serial + " is older than the " + std::to_string(m_config.minPolicySerial) + " the settings ask for";
    if (policy.expired(m_host.now())) return serial + " expired " + when(*policy.expires) + ". Is this computer's clock right?";
    if (policy.serial < m_state.policySerial) return serial + " is older than " + std::to_string(m_state.policySerial) + ", which was already used here";
    if (policy.serial == m_state.policySerial)
        return sha256 == m_state.policySha256 ? std::string() : serial + " changed without a new number";
    State next = m_state;
    next.policySerial = policy.serial;
    next.policySha256 = sha256;
    std::string why;
    return save(std::move(next), &why) ? std::string() : why;
}

Engine::Offer Engine::offerFor(const Policy &policy, const Product &product) const
{
    ResolveContext ctx{product.name, product.channel, m_host.platform(), machineId(), m_config.hostGroups, {}};
    if (const auto it = m_state.products.find(product.name); it != m_state.products.end()) ctx.installed = it->second.installed;
    const Resolution r = policy.resolve(ctx);
    using Action = Resolution::Action;
    if (r.action == Action::Blocked) return {Offer::Kind::Refused, r.target, r.reason, {}};
    if (r.action == Action::Downgrade) return backTo(product, *r.target);
    if (r.action == Action::None) return {Offer::Kind::Current, {}, ctx.installed ? std::string() : r.reason, {}};
    const auto manifest = Release::manifest(m_host, m_config, m_keys, product, *r.target);
    if (!manifest) return {Offer::Kind::Refused, r.target, manifest.error().message, {}};
    bool settings = false;
    if (const std::string why = refusal(*manifest, product, &settings); !why.empty()) return {Offer::Kind::Refused, r.target, why, {}, {}, settings};
    if (ctx.installed && !manifest->upgradeFrom.contains(*ctx.installed)) return {Offer::Kind::Refused, r.target, "Cannot be installed over " + ctx.installed->toString(), {}};
    const Artifact &artifact = *manifest->artifactFor(m_host.platform());
    Offer offer{Offer::Kind::Ready, r.target, {}, artifact, manifest->notesMarkdown};
    const auto &channels = policy.product(product.name)->channels;
    if (const auto it = channels.find(product.channel); it != channels.end() && it->second.version == *r.target) {
        offer.forceAfterHours = it->second.forceAfterHours;
        offer.floor = it->second.installAt;
    }
    offer.until = notBefore(policy, product, *r.target);
    if (!offer.until) return offer;
    offer.kind = Offer::Kind::Waiting;
    offer.reason = "Not before " + when(*offer.until);
    return offer;
}

Engine::Offer Engine::backTo(const Product &product, const Version &version) const
{
    Offer older = exactly(product, version);
    const Offer current = exactly(product, *m_state.products.at(product.name).installed, true);
    const std::string why = older.kind == Offer::Kind::Ready ? uninstallRefusal(product, current, older) : older.reason;
    if (!why.empty()) return {Offer::Kind::Refused, version, "The publisher goes back to " + version.toString() + ". " + why, {}, {}, older.settings};
    older.back = true;
    return older;
}

// For going back and installing again: a person's choice, but never of a version the publisher recalled. `leaving`: it is only
// asked how that version goes away, and a recalled one should.
Engine::Offer Engine::exactly(const Product &product, const Version &version, bool leaving) const
{
    const auto refused = [&](std::string why) { return Offer{Offer::Kind::Refused, version, std::move(why), {}}; };
    const ProductPolicy *policy = m_policy ? m_policy->product(product.name) : nullptr;
    if (!policy) return refused("The publisher's list does not have " + product.name);
    if (!leaving && policy->isRecalled(version)) return refused(version.toString() + " was recalled by its publisher");
    const auto manifest = Release::manifest(m_host, m_config, m_keys, product, version);
    if (!manifest) return refused(manifest.error().message);
    bool settings = false;
    if (const std::string why = refusal(*manifest, product, &settings); !why.empty()) {
        Offer no = refused(why);
        no.settings = settings;
        return no;
    }
    Offer offer{Offer::Kind::Ready, version, {}, *manifest->artifactFor(m_host.platform()), manifest->notesMarkdown};
    offer.undoable = manifest->undoAllowed;
    offer.olderToo = manifest->downgradeAllowed;
    return offer;
}

std::string Engine::refusal(const Manifest &m, const Product &product, bool *settings) const
{
    if (m.minAgent && *m.minAgent > kVersion) return "Needs Updraft " + m.minAgent->toString();
    const Artifact *a = m.artifactFor(m_host.platform());
    if (!a) return "Not made for this system (" + m_host.platform() + ")";
    if (product.self && (a->external() || m_host.program().empty())) return a->external() ? "Updraft itself must come as an Updraft package" : "This client cannot replace itself";
    if (!product.healthCheck.empty() && !m_host.tellsHowItEnded(product.healthCheck[0])) return "This system cannot run the health check in the settings";
    if (!a->external()) {
        if (!m_host.computer()) return "Updraft packages cannot be installed on this system";
        return a->url.empty() && Paths::validName(a->asset) ? std::string() : "The file's name cannot be used here";
    }
    Address vendor;
    if (const std::string why = a->url.empty() ? std::string() : vendorAddress(*a, &vendor); !why.empty()) return why;
    const std::string name = fileName(*a);
    if (!Paths::validName(name)) return "The file's name cannot be used here";
    if (a->installer->signer && !m_host.checksSigner(*a->installer->signer, Paths::extension(name))) return "The vendor's signature cannot be checked here";
    const std::string system = m_host.refusal(*a->installer, Paths::extension(name));
    if (!system.empty()) return system;
    const std::string owner = ownerRefusal(*a->installer, product);
    *settings = !owner.empty();
    return owner;
}

std::string Engine::fileName(const Artifact &a) { return a.url.empty() ? a.asset : a.url.substr(a.url.rfind('/') + 1); }

// A file that stays on the vendor's server, named by its address, size and SHA-256.
std::string Engine::vendorAddress(const Artifact &a, Address *from) const
{
    if (!m_host.speaksHttps()) return "The vendor's web address cannot be used here: publish the file itself";
    std::string why;
    const auto address = Address::parse(a.url, m_host.paths(), &why, true);
    if (!address || address->kind() != Address::Kind::Https) return "The vendor's web address cannot be used here";
    if (!Words::has(m_config.external.hosts, address->server())) return "Not allowed in the settings (external_installers.hosts): " + address->server();
    *from = *address;
    from->stayOn(m_config.external.hosts);
    return {};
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

InstallGate::Result Engine::gate(const Product &product, const Offer &offer) const
{
    const auto it = m_state.products.find(product.name);
    const ProductState p = it == m_state.products.end() ? ProductState{} : it->second;
    const bool chosen = p.later && offer.version && p.later->version == *offer.version;
    InstallGate::Inputs in;
    in.now = m_host.now();
    in.publisherNext = offer.until;
    in.automatic = product.automatic;
    in.approved = chosen;
    if (chosen) in.chosen = p.later->at;
    in.since = p.since;
    in.floor = offer.floor;
    in.forceAfterHours = offer.forceAfterHours;
    in.schedule = product.schedule.empty() ? &m_config.schedule : &product.schedule;
    in.window = &m_config.window;
    return InstallGate::decide(in);
}

// A version that was tried before, however it ended, waits for a person; so does an installer that asks questions.
bool Engine::due(const Product &product) const
{
    const auto found = m_offers.find(product.name);
    if (m_state.paused || found == m_offers.end() || found->second.kind != Offer::Kind::Ready || found->second.attended()) return false;
    const Offer &offer = found->second;
    const auto it = m_state.products.find(product.name);
    if (it == m_state.products.end()) return gate(product, offer).reason.empty();
    const ProductState &p = it->second;
    if (p.skipped == offer.version) return false;
    const bool tried = p.last.result != Attempt::Result::None && p.last.version == *offer.version;
    const bool chosen = p.later && p.later->version == *offer.version;
    return (!tried || chosen) && gate(product, offer).reason.empty();
}

void Engine::installAutomatic()
{
    std::vector<const Product *> all;
    for (const Product &p : m_config.products)
        if (due(p)) all.push_back(&p);
    installThese(all);
}

void Engine::installThese(const std::vector<const Product *> &all)
{
    m_step.of = int(all.size());
    for (const Product *p : all) {
        std::string why;   // kept in the state, where status() reads it
        run(*p, Offer(m_offers[p->name]), &why);
        ++m_step.number;
    }
    m_step = {};
    m_host.step(m_step);
}

// Of one package, fetching it is a bit less than half of the way, and installing it the other.
void Engine::say(const std::string &what, const Product &product, const Offer &offer) const
{
    constexpr int kFetched = 45, kChecked = 55;
    Step step = m_step;
    if (what == "Installing") step.from = kChecked;
    else if (what == "Checking") step.from = kFetched, step.to = kChecked;
    else step.to = kFetched;
    m_host.step(step);
    m_host.working(what + " " + product.name + " " + offer.version->toString());
}

bool Engine::known(const std::string &product, std::string *why) const
{
    if (!m_config.product(product)) { *why = product + " is not in the settings"; return false; }
    if (!m_offers.count(product)) { *why = "Not checked yet"; return false; }
    return true;
}

bool Engine::pause(bool paused, std::string *why)
{
    State next = m_state;
    next.paused = paused;
    return save(std::move(next), why);
}

bool Engine::skip(const std::string &product, std::string *why)
{
    if (!known(product, why)) return false;
    const Offer &offer = m_offers[product];
    if (offer.kind != Offer::Kind::Ready && offer.kind != Offer::Kind::Waiting) { *why = "There is nothing to skip"; return false; }
    State next = m_state;
    next.products[product].skipped = offer.version;
    next.products[product].later.reset();
    return save(std::move(next), why);
}

bool Engine::offerAgain(const std::string &product, std::string *why)
{
    if (!m_config.product(product)) { *why = product + " is not in the settings"; return false; }
    State next = m_state;
    next.products[product].skipped.reset();
    return save(std::move(next), why);
}

std::optional<base::TimePoint> Engine::laterTime(const std::string &text, base::TimePoint now, std::string *why)
{
    std::string iso = Text::trimmed(text);
    if (const std::size_t space = iso.find(' '); space != std::string::npos) iso[space] = 'T';
    const auto at = iso.size() == 16 ? InstallSchedule::parseTime(iso) : std::nullopt;
    if (!at) *why = "Write it like 2026-12-20 02:00";
    else if (*at <= now) *why = "That time has passed";
    else if (*at > now + std::chrono::hours(24 * 366)) *why = "That is more than a year away";
    else return at;
    return std::nullopt;
}

bool Engine::later(const std::string &product, const std::string &when, std::string *why)
{
    if (!known(product, why)) return false;
    const Offer &offer = m_offers[product];
    if (offer.kind != Offer::Kind::Ready && offer.kind != Offer::Kind::Waiting) { *why = "There is nothing to install"; return false; }
    if (offer.attended()) { *why = "It asks questions: install it while somebody is here"; return false; }
    Later later{*offer.version, {}};
    if (when == "window") {
        const Product &p = *m_config.product(product);
        if (p.schedule.empty() && m_config.schedule.empty() && !m_config.window.enabled) { *why = "The settings have no maintenance_window or install_schedule"; return false; }
    } else {
        later.at = laterTime(when, m_host.now(), why);
        if (!later.at) return false;
    }
    State next = m_state;
    next.products[product].later = later;
    next.products[product].skipped.reset();
    return save(std::move(next), why);
}

bool Engine::setChannel(const std::string &product, const std::string &channel, std::string *why)
{
    if (!known(product, why)) return false;
    const ProductPolicy *policy = m_policy->product(product);
    if (!policy || !policy->channels.count(channel)) { *why = "There is no channel \"" + channel + "\""; return false; }
    State next = m_state;
    next.products[product].channel = channel;
    next.products[product].later.reset();
    if (!save(std::move(next), why)) return false;
    Product &p = *std::find_if(m_config.products.begin(), m_config.products.end(), [&](const Product &x) { return x.name == product; });
    p.channel = channel;
    m_offers[product] = offerFor(*m_policy, p);
    noteOffers();
    return true;
}

std::string Engine::uninstallRefusal(const Product &product, const Offer &current, const Offer &older) const
{
    if (current.kind != Offer::Kind::Ready) return current.reason;
    const Artifact &a = current.artifact;
    if (!a.external() && !older.artifact.external()) return {};   // a package clears away what the other one left
    if (m_host.replaces(Paths::extension(fileName(a)))) return {};
    const std::string by = ": remove " + product.name + " " + current.version->toString() + " by hand, then install the older version";
    if (!a.external() || !a.installer->uninstall || a.installer->uninstall->program.empty()) return "The publisher names no way to uninstall it" + by;
    const std::string program = Text::replaceAll(a.installer->uninstall->program, "{root}", a.installer->root);
    if (!m_host.tellsHowItEnded(program)) return "This system cannot tell how an uninstaller ended" + by;
    return m_host.paths().absolute(program) ? std::string() : "Its uninstaller has no full path" + by;
}

// "" = it is gone, or the older one takes its place.
std::string Engine::uninstall(const Offer &current) const
{
    if (!current.artifact.external()) return {};
    const InstallerSpec &spec = *current.artifact.installer;
    if (m_host.replaces(Paths::extension(fileName(current.artifact)))) return {};
    RunRequest r;
    r.file = Text::replaceAll(spec.uninstall->program, "{root}", spec.root);
    r.folder = m_host.paths().join(m_folder, "work");
    r.args = spec.uninstall->args;
    for (std::string &a : r.args) a = Text::replaceAll(a, "{root}", spec.root);
    r.timeoutSeconds = spec.timeoutMinutes * 60;
    if (Text::join(r.args, " ").find("{file}") != std::string::npos) return "Its uninstaller needs the installer, which is not kept here";
    m_host.working("Removing " + current.version->toString());
    const RunResult result = m_host.runInstalled(r);
    if (result.end == RunResult::End::Exited && (Words::has(spec.successCodes, result.exitCode) || Words::has(spec.rebootCodes, result.exitCode))) return {};
    if (result.end == RunResult::End::Exited) return "Its uninstaller ended with code " + std::to_string(result.exitCode);
    return result.error.empty() ? "Its uninstaller did not finish" : "Its uninstaller: " + result.error;
}

// The older one is fetched and checked before anything is removed.
bool Engine::rollBack(const std::string &name, std::string *why, bool byItself)
{
    if (!known(name, why)) return false;
    const Product &product = *m_config.product(name);
    const ProductState before = m_state.products[name];
    if (!before.installed || !before.previous || !(*before.previous < *before.installed)) { *why = "There is no earlier version to go back to"; return false; }
    const Offer older = exactly(product, *before.previous);
    if (older.kind != Offer::Kind::Ready) { *why = older.reason; return false; }
    if (!byItself && !older.olderToo && !exactly(product, *before.installed, true).undoable) {
        *why = "The publisher does not allow going back from " + before.installed->toString();
        return false;
    }
    return goBack(product, older, true, why);
}

bool Engine::goBack(const Product &product, const Offer &older, bool chosen, std::string *why)
{
    const Version leaving = *m_state.products[product.name].installed;
    const Offer current = exactly(product, leaving, true);
    std::string file;
    *why = uninstallRefusal(product, current, older);
    if (why->empty()) *why = fetch(product, older, &file);
    if (!why->empty()) return false;
    if (*why = uninstall(current); !why->empty()) {
        std::string unsaved;
        remember(product, Attempt::Result::Failed, chosen ? leaving : *older.version, "Could not be rolled back: " + *why, &unsaved);
        return false;
    }
    State next = m_state;
    ProductState &p = next.products[product.name];
    if (chosen) p.skipped = leaving;
    p.later.reset();
    if (older.artifact.external()) {   // the newer one is gone; a package takes its place in one step
        p.previous.reset();
        p.installed.reset();
    }
    if (!save(std::move(next), why)) return false;
    Product plain = product;
    plain.healthCheck.clear();   // the way out is never blocked by it
    const bool done = execute(plain, older, file, why);
    m_offers[product.name] = offerFor(*m_policy, product);
    return done;
}

bool Engine::reinstall(const std::string &name, std::string *why)
{
    if (!known(name, why)) return false;
    const Product &product = *m_config.product(name);
    const auto installed = m_state.products[name].installed;
    if (!installed) { *why = name + " is not installed"; return false; }
    const Offer again = exactly(product, *installed);
    if (again.kind != Offer::Kind::Ready) { *why = again.reason; return false; }
    const Offer offered = m_offers[name];
    const bool done = run(product, again, why);
    m_offers[name] = offered;   // a newer one is still on offer
    return done;
}

void Engine::installAll()
{
    std::vector<const Product *> all;
    for (const Product &p : m_config.products) {
        const Offer &offer = m_offers[p.name];
        const bool skipped = m_state.products[p.name].skipped == offer.version;
        if (!skipped && offer.kind == Offer::Kind::Ready && !offer.attended()) all.push_back(&p);
    }
    installThese(all);
}

bool Engine::remember(const Product &product, Attempt::Result result, const Version &version, const std::string &message, std::string *why)
{
    ProductState &p = m_state.products[product.name];
    p.last = {result, version, m_host.now(), Charset::toUtf8(message, m_host.charset())};   // it may be the system's own words
    if (result == Attempt::Result::Installed) {
        if (p.installed && *p.installed != version) p.previous = p.installed;
        p.installed = version;
        p.skipped = p.skipped == version ? std::nullopt : p.skipped;
    }
    if (p.later && p.later->version == version) p.later.reset();
    if (result != Attempt::Result::Started) m_state.ended(product.name, p.last);
    return m_file.save(m_state, why);
}

std::string Engine::fetch(const Product &product, const Offer &offer, std::string *file) const
{
    const Paths paths = m_host.paths();
    const std::string work = paths.join(m_folder, "work");
    if (!m_host.makeFolder(work)) return "Cannot create " + work;
    // a short name of our own: COMMAND.COM cannot start a long one
    *file = paths.join(work, "package" + Paths::extension(fileName(offer.artifact)));
    if (m_takesOver && Files::matches(m_host, *file, offer.artifact.size, offer.artifact.sha256)) return {};   // the client before fetched it
    m_host.remove(*file);
    say(m_config.updates.kind() == Address::Kind::Folder ? "Copying" : "Downloading", product, offer);
    std::string why;
    Address from;
    if (offer.artifact.url.empty()) from = Release::folder(m_config, product, *offer.version).under(offer.artifact.asset);
    else if (why = vendorAddress(offer.artifact, &from); !why.empty()) return why;
    return Files::copyChecked(m_host, from, *file, offer.artifact.size, offer.artifact.sha256, &why) ? std::string() : why;
}

bool Engine::run(const Product &product, const Offer &offer, std::string *why)
{
    if (offer.back) return goBack(product, offer, false, why);
    std::string file;
    *why = fetch(product, offer, &file);
    if (!why->empty()) {   // nothing ran, so nothing is recorded: the next check may try again
        m_offers[product.name] = {Offer::Kind::Refused, offer.version, *why, {}};
        return false;
    }
    return execute(product, offer, file, why);
}

std::string Engine::health(const Product &product) const
{
    if (product.healthCheck.empty()) return {};
    m_host.working("Checking " + product.name);
    RunRequest r;
    r.file = product.healthCheck[0];
    r.folder = m_host.paths().join(m_folder, "work");
    r.args.assign(product.healthCheck.begin() + 1, product.healthCheck.end());
    r.timeoutSeconds = product.healthCheckSeconds;
    const RunResult result = m_host.runInstalled(r);
    if (result.end == RunResult::End::Exited && result.exitCode == 0) return {};
    if (result.end == RunResult::End::Exited) return "code " + std::to_string(result.exitCode);
    return result.end == RunResult::End::TimedOut ? "not finished after " + std::to_string(r.timeoutSeconds) + " s" : result.error.empty() ? "no answer" : result.error;
}

bool Engine::execute(const Product &product, const Offer &offer, const std::string &file, std::string *why)
{
    if (!offer.artifact.external()) return setUp(product, offer, file, why);
    const InstallerSpec &spec = *offer.artifact.installer;
    if (!remember(product, Attempt::Result::Started, *offer.version, {}, why)) return false;   // no record, no run

    say("Checking", product, offer);
    RunResult result;
    if (!Files::matches(m_host, file, offer.artifact.size, offer.artifact.sha256))   // once more, right before it runs
        result.error = "The file changed on this computer before it could run";
    else if (result.error = spec.signer ? m_host.signerProblem(file, *spec.signer) : std::string(); result.error.empty()) {
        say("Installing", product, offer);
        result = m_host.run({file, m_host.paths().join(m_folder, "work"), spec.type, Arguments::of(spec, file), spec.timeoutMinutes * 60, offer.artifact.size, spec.attended, m_config.applications, spec.signer});
    }

    bool restart = offer.artifact.requiresReboot;
    const Attempt end = judge(spec, result, &restart);
    if (result.end == RunResult::End::Exited || result.end == RunResult::End::NotStarted) m_host.remove(file);   // else it may still be in use
    if (end.result == Attempt::Result::Installed && restart) m_state.products[product.name].restartAsked = m_host.now();
    if (end.result == Attempt::Result::Installed && !restart)   // after a restart it could only be wrong now
        if (const std::string ill = health(product); !ill.empty()) return unhealthy(product, offer, ill, why);
    std::string unsaved;
    const bool saved = remember(product, end.result, *offer.version, end.message, &unsaved);
    if (end.result == Attempt::Result::Installed) m_offers[product.name] = {Offer::Kind::Current, {}, {}, {}};
    *why = saved ? end.message : unsaved;
    return saved && end.result != Attempt::Result::Failed;
}

bool Engine::setUp(const Product &product, const Offer &offer, const std::string &file, std::string *why)
{
    if (product.self && !m_takesOver && !m_host.replacesRunning()) return handOver(product, offer, file, why);
    const auto before = m_state.products[product.name].installed;
    const int way = before ? Version::compare(*offer.version, *before) : 0;
    if (!remember(product, Attempt::Result::Started, *offer.version, {}, why)) return false;   // no record, no run
    say("Checking", product, offer);
    Setup setup(m_host, m_folder);
    bool restart = offer.artifact.requiresReboot;
    std::string failed, unsaved;
    if (!Files::matches(m_host, file, offer.artifact.size, offer.artifact.sha256)) failed = "The file changed on this computer before it could be opened";
    else {
        say("Installing", product, offer);
        failed = setup.install(file, {product.name, offer.version->toString(), before ? before->toString() : "", !before ? "install" : way > 0 ? "upgrade" : way < 0 ? "downgrade" : "repair", m_config.applications, 3600, product.self ? m_folder : std::string(), offer.artifact.size}, &restart);
    }
    m_host.remove(file);
    if (failed.empty() && product.self)
        if (failed = proof(own(m_folder), *offer.version); !failed.empty()) setup.putBack();
    if (const std::string ill = failed.empty() && !restart ? health(product) : std::string(); !ill.empty()) {
        const std::string left = setup.putBack();
        failed = "Health check failed (" + ill + ")" + (!left.empty() ? ". " + left : before ? ", back to " + before->toString() : ", and removed again");
    }
    if (failed.empty())
        if (failed = setup.keep(); !failed.empty()) setup.putBack();
    return finished(product, offer, restart, failed, why);
}

bool Engine::finished(const Product &product, const Offer &offer, bool restart, const std::string &failed, std::string *why)
{
    std::string unsaved;
    if (!failed.empty()) {
        *why = remember(product, Attempt::Result::Failed, *offer.version, failed, &unsaved) ? failed : unsaved;
        return false;
    }
    if (restart) m_state.products[product.name].restartAsked = m_host.now();
    m_offers[product.name] = {Offer::Kind::Current, {}, {}, {}};
    return remember(product, Attempt::Result::Installed, *offer.version, {}, why);
}

std::string Engine::own(const std::string &folder) const { return m_host.paths().join(folder, m_host.paths().name(m_host.program())); }

std::string Engine::proof(const std::string &program, const Version &version) const
{
    if (!m_host.tellsHowItEnded(program)) return {};   // Mac OS 9: it shows when it opens
    RunRequest r;
    r.file = program;
    r.folder = m_host.paths().join(m_folder, "work");
    r.args = {"is-version", version.toString()};
    r.timeoutSeconds = 60;
    const RunResult result = m_host.runInstalled(r);
    return result.end == RunResult::End::Exited && result.exitCode == 0 ? std::string() : "The new version does not run on this computer";
}

// Windows 95 lets nobody replace a program that runs. So the new client is put beside this one, shows that it runs, and does the
// rest once this one has ended: Cli's take-over.
bool Engine::handOver(const Product &product, const Offer &offer, const std::string &file, std::string *why)
{
    const std::string next = m_host.paths().join(m_folder, "next");
    if (!remember(product, Attempt::Result::Started, *offer.version, {}, why)) return false;
    say("Checking", product, offer);
    Setup setup(m_host, m_folder);
    bool restart = false;
    std::string failed;
    if (!Files::matches(m_host, file, offer.artifact.size, offer.artifact.sha256)) failed = "The file changed on this computer before it could be opened";
    else {
        say("Installing", product, offer);
        failed = setup.install(file, {product.name, offer.version->toString(), {}, "install", m_config.applications, 3600, next, offer.artifact.size, true}, &restart);
    }
    if (failed.empty())
        if (failed = proof(own(next), *offer.version); !failed.empty()) setup.putBack();
    if (failed.empty()) failed = setup.keep();
    if (!failed.empty()) {
        m_host.remove(file);
        return finished(product, offer, false, failed, why);
    }
    RunRequest r;
    r.file = own(next);
    r.folder = next;
    r.args = {"take-over", product.name};
    r.attended = true;   // it waits for this one's end, not the other way round
    if (const RunResult started = m_host.runInstalled(r); started.end == RunResult::End::NotStarted) return finished(product, offer, false, started.error, why);
    m_handedOver = true;
    m_offers[product.name] = {Offer::Kind::Current, {}, {}, {}};
    return true;
}

bool Engine::takeOver(const std::string &name, std::string *why)
{
    if (!known(name, why)) return false;
    const Product &product = *m_config.product(name);
    const Offer me = exactly(product, kVersion);
    if (!product.self || me.kind != Offer::Kind::Ready) {
        *why = product.self ? me.reason : name + " is not Updraft itself";
        return product.self && finished(product, {me.kind, kVersion, {}, {}}, false, me.reason, why);
    }
    return run(product, me, why);
}

// The new version is there, but does not work: back to the one before, where that is possible.
bool Engine::unhealthy(const Product &product, const Offer &offer, const std::string &ill, std::string *why)
{
    ProductState &p = m_state.products[product.name];
    if (p.installed && *p.installed != *offer.version) p.previous = p.installed;
    p.installed = offer.version;
    m_offers[product.name] = {Offer::Kind::Current, {}, {}, {}};
    const std::string said = "Health check failed (" + ill + ")";
    std::string back;
    if (!remember(product, Attempt::Result::Failed, *offer.version, said, why)) return false;
    const bool older = p.previous && *p.previous < *offer.version && rollBack(product.name, &back, true);
    *why = said + (older ? ", back to " + m_state.products[product.name].installed->toString() : back.empty() ? "" : ". " + back);
    return false;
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
    const bool open = s.canInstall || offer.kind == Offer::Kind::Waiting;
    s.skipped = open && p.skipped == offer.version;
    s.canLater = open && !offer.attended();
    s.canWindow = s.canLater && (!product.schedule.empty() || !m_config.schedule.empty() || m_config.window.enabled);
    s.canReinstall = p.installed && offer.kind != Offer::Kind::NotChecked;
    if (s.canReinstall && p.previous && *p.previous < *p.installed) s.previous = p.previous->toString();
    s.restart = p.restartAsked.has_value();
    s.notes = offer.notes;
    s.channel = product.channel;
    s.attended = s.canInstall && offer.attended();
    describe(s, product, p, offer);
    return s;
}

// The most pressing thing first.
void Engine::describe(ProductStatus &s, const Product &product, const ProductState &p, const Offer &offer) const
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
    if (product.self && m_handedOver) return say(K::Restart, "Restart", "Updraft starts again as " + p.last.version.toString());
    if (same && p.last.result == R::Started) return say(K::Failed, "Interrupted", "Interrupted: " + p.last.version.toString() + " may be half installed", "Install it again.");
    if (s.skipped) return say(K::Skipped, "Skipped", "Skipped until there is a version after " + s.available);
    if (offer.kind == Offer::Kind::Waiting) return say(K::Waiting, "Waiting", offer.reason);
    if (offer.kind == Offer::Kind::Refused)
        return say(K::Blocked, "Blocked", offer.reason, offer.settings ? "Whoever looks after this computer can change that in config.jsn." : "Tell whoever publishes it.");
    if (same && p.last.result == R::Failed) return say(K::Failed, "Failed", "Failed: " + p.last.message, "Try again, or tell whoever publishes it.");
    if (same && p.last.result == R::Opened) return say(K::Waiting, "Opened", p.last.message);
    if (s.restart) return say(K::Restart, "Restart", "Restart to finish", "Restart this computer.");
    if (offer.kind == Offer::Kind::Ready) {
        const auto g = gate(product, offer);
        const bool byItself = !s.attended && !m_state.paused && !g.reason.empty() && g.until;
        const std::string manual = offer.back ? "The publisher goes back to " + s.available : "Ready to install";
        return say(K::Ready, byItself && g.reason != "approval" ? "Scheduled" : "Ready", byItself ? "Installs by itself after " + when(*g.until) : manual);
    }
    if (product.self && p.installed && *p.installed != kVersion) return say(K::Restart, "Restart", "Open Updraft again to finish", "Quit Updraft and open it again.");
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
