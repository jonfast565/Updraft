#include "updraft/legacy/Engine.h"

#include "OwnInstaller.h"

#include "Arguments.h"
#include "updraft/base/BuildVersion.h"
#include "updraft/base/Crypto.h"
#include "updraft/base/LocalTime.h"
#include "updraft/base/Text.h"
#include "updraft/fleet/Rights.h"
#include "updraft/legacy/CentralSettings.h"
#include "updraft/legacy/Desk.h"
#include "updraft/legacy/Download.h"
#include "updraft/legacy/Files.h"
#include "updraft/legacy/ProductStatus.h"
#include "updraft/legacy/Release.h"
#include "updraft/legacy/Setup.h"
#include "updraft/model/GoingBack.h"
#include "updraft/model/MachineKey.h"
#include "updraft/model/PolicyTarget.h"
#include "updraft/model/UndoRule.h"
#include "Words.h"

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <utility>

namespace updraft::legacy
{

using base::Text;
using base::Version;

namespace
{

const Version kVersion = *Version::parse(base::BuildVersion::text()); // what a manifest's min_agent is compared with

}

Engine::Engine(Host& host, Config config, std::string folder)
    : m_host(host),
      m_config(std::move(config)),
      m_folder(std::move(folder)),
      m_file(host, m_folder)
{}

std::string Engine::machineId() const
{
    if (!m_config.machineId.empty())
    {
        return m_config.machineId;
    }

    return m_state.machine.empty() ? base::Crypto::sha256Hex(m_host.machineName()).substr(0, 32) : m_state.machine;
}

// All computers without a name would share one ID and be in the same part of a staged rollout. This one only has to
// differ.
bool Engine::nameMachine(std::string* why)
{
    if (!m_config.machineId.empty() || !m_state.machine.empty() || !m_host.machineName().empty())
    {
        return true;
    }

    m_state.machine =
        base::Crypto::sha256Hex(base::Time::toIso(m_host.now()) + "/" + std::to_string(m_host.uptimeSeconds()))
            .substr(0, 32);
    return m_file.save(m_state, why);
}

std::string Engine::when(base::TimePoint t)
{
    return base::LocalTime::text(t);
}

std::string Engine::clock() const
{
    return when(m_host.now());
}

// Which scripts run by themselves, and when next: names and times, nothing of what they do.
void Engine::addSchedules(Facts* out) const
{
    fleet::TaskBook tasks;

    tasks.restore(m_state.tasks);

    for (const auto& t : tasks.coming(m_host.now()))
    {
        out->push_back({ "Scheduled script", t.name + ", " + (t.next ? when(*t.next) : "paused") });
    }
}

std::vector<std::pair<std::string, std::string>> Engine::facts() const
{
    Facts out;

    addHealth(&out);
    addHelp(&out);
    addSchedules(&out);

    for (const auto& [name, value] : Facts
    {
        { "Updraft", kVersion.toString() },
        { "Platform", platform() },
        { "Machine", machineId() },
        { "Updates from", m_config.updates.text() }
    })
    {
        out.push_back({ name, value });
    }

    addDetails(&out);
    out.push_back(
    {
        "Policy serial", m_state.policies.lastSerial() < 0 ? "none yet" : std::to_string(m_state.policies.lastSerial())
    });
    out.push_back(
    {
        "Trust file", (m_trust.file() ? std::to_string(m_trust.serial()) : "none yet") +
                          (m_trustRefused.empty() ? "" : ". The newest was refused: " + m_trustRefused)
    });

    if (hasFleet())
    {
        addFleet(&out);
    }

    out.push_back({ "Updates", m_state.paused ? "paused" : "on" });

    if (const auto proxy = m_config.updates.web() ? m_host.proxyFor(m_config.updates.server()) : std::nullopt)
    {
        out.push_back({ "Proxy", proxy->text() });
    }

    addCatalogue(&out);

    if (!m_config.locks.empty())
    {
        out.push_back({ "Locked here", Text::join(m_config.locks, ", ") });
    }

    if (!m_config.hostGroups.empty())
    {
        out.push_back({ "Groups", Text::join(m_config.hostGroups, ", ") });
    }

    return out;
}

void Engine::addDetails(Facts* out) const
{
    const ComputerDetails computer = details();
    for (const auto& [name, value] :
    {
        std::pair{ "Computer name", computer.name },
        { "System", computer.system },
        { "Maker", computer.maker },
        { "Model", computer.model },
        { "Serial number", computer.serial },
        { "Processor", computer.processor },
        { "Signed in", computer.user },
        { "IP address", Text::join(computer.addresses, ", ") },
        { "MAC address", Text::join(computer.macs, ", ") }
    })
    {
        if (!value.empty())
        {
            out->push_back({ name, value });
        }
    }
}

void Engine::addFleet(Facts* out) const
{
    const State::Member& me = m_state.member;
    const SettingsKeeper keeper = SettingsKeeper::parse(m_state.settings);
    const auto sent = SettingsSchema::in(keeper.over(base::Json(base::Json::Object{})));

    const auto isInForce = [this](const auto* entry)
    {
        return !SettingsSchema::locked(entry->path, m_config.locks);
    };

    const auto inForce = std::count_if(sent.begin(), sent.end(), isInForce);
    const std::size_t ignored = CentralSettings::ignored(keeper, m_host).size();

    out->push_back(
        {
            "Fleet server", m_config.report.server->text() +
                                (m_fleetTrouble.empty() ? me.joined() ? "" : ", not joined" : ": " + m_fleetTrouble)
        });

    if (me.joined())
    {
        out->push_back({ "Key of this computer", KeyFingerprint::of(std::string_view(me.key).substr(32)) });
    }

    addCommands(out);
    out->push_back(
        {
            "Settings by the fleet",
            std::to_string(inForce) + (ignored ? ", " + std::to_string(ignored) + " of them not possible here" : "")
        });
}

void Engine::addCommands(Facts* out) const
{
    const std::string more =
        std::string(m_config.scripts.enabled ? ", scripts" : "") + (m_config.collect.enabled ? ", files" : "");

    out->push_back({ "Commands", m_config.report.commands ? "yes" + more : "no" });

    const Config::Desktop& desktop = m_config.desktop;
    if (m_host.screen())
    {
        out->push_back(
        {
            "Screen sharing", !desktop.enabled
                                  ? "no"
                                  : std::string(desktop.control ? "see and control" : "see") +
                                        (desktop.ask ? ", asks each time" : ", without asking")
        });
    }

    if (!m_state.commands.last.empty())
    {
        out->push_back({ "Last command", m_state.commands.last });
    }
}

void Engine::addCatalogue(Facts* out) const
{
    const Catalog* catalog = m_catalogue ? m_catalogue->current() : nullptr;

    out->push_back(
    {
        "Software catalogue", !m_catalogueTrouble.empty() ? m_catalogueTrouble
                              : catalog ? std::to_string(catalog->serial) + ", " +
                                              std::to_string(catalog->packages.size()) + " packages"
                                        : "none yet"
    });
    out->push_back(
    {
        "Vendors' installers", !m_config.external.enabled ? "off"
                               : m_config.external.withoutGrant
                                   ? "on, without a grant for its own products"
                                   : "as the catalogue allows"
    });
}

bool Engine::open(std::string* why)
{
    if (!m_host.makeFolder(m_folder))
    {
        *why = "Cannot create " + m_folder;

        return false;
    }

    auto state = m_file.load(why);

    if (!state)
    {
        return false;
    }

    m_state = std::move(*state);
    m_trust = Trust(m_config.rootKey);
    m_trust.restore(m_state.trust);

    const base::TimePoint started = m_host.now() - std::chrono::seconds(m_host.uptimeSeconds());
    for (auto& [name, p] : m_state.products)
    {
        if (p.restartAsked && started > *p.restartAsked)
        {
            p.restartAsked.reset();
        }
    }

    for (Product& p : m_config.products)
    {
        if (const auto it = m_state.products.find(p.name); it != m_state.products.end() && !it->second.channel.empty())
        {
            p.channel = it->second.channel;
        }
    }

    m_host.useProxy(m_config.proxy);

    if (!nameMachine(why))
    {
        return false;
    }

    const auto saveState = [this](std::string* w)
    {
        return m_file.save(m_state, w);
    };

    m_catalogue = std::make_unique<Catalogue>(m_host, m_config, m_state, m_trust, scopeId(), m_folder, saveState);
    m_catalogue->load();

    for (const auto& [id, choice] : State::Chosen(m_state.chosen))
    {
        enlist(id);
    }

    if (hasFleet())
    {
        joinFleet();
    }

    settle(); // what it finds is for the fleet, too

    if (!m_takesOver)
    {
        dropFailedChoices();
    }

    if (m_commands && !m_takesOver)
    {
        m_commands->interrupted(kVersion.toString());
    }

    return true;
}

void Engine::joinFleet()
{
    const auto save = [this](std::string* w)
    {
        return m_file.save(m_state, w);
    };

    m_membership = std::make_unique<Membership>(m_host, m_config, m_state, m_trust, scopeId(), save);
    m_commands = std::make_unique<Commands>(m_host, m_config, m_state, m_trust, scopeId(), m_folder, save);
}

bool Engine::talk(bool takeCommands)
{
    keepSystem();

    if (!m_membership)
    {
        return false;
    }

    m_host.working("Asking the fleet server");

    const std::string trust = followTrust(); // it says which server is the fleet's
    bool news = false;

    m_fleetTrouble = m_membership->talk(about(), *m_commands, takeCommands, &news);

    if (m_membership->reached())
    {
        systemTold();
    }

    if (!m_fleetTrouble.empty() && !trust.empty())
    {
        m_fleetTrouble += " (" + trust + ")";
    }

    if (!m_config.enrollCode.empty() && m_state.member.joined())
    {
        Membership::dropCode(m_host, m_folder); // others could read it; used twice it does no harm
    }

    return news;
}

void Engine::obey()
{
    if (!m_commands)
    {
        return;
    }

    std::string why;
    if (hasOrders())
    {
        const auto checkNow = [this, &why]
        {
            return check(&why);
        };

        const auto setPaused = [this, &why](bool paused)
        {
            return pause(paused, &why);
        };

        const auto installOrderedNow = [this](const fleet::Command& c)
        {
            return ordered(c);
        };

        const auto goBackOrdered = [this](const fleet::Command& c)
        {
            return orderedBack(c);
        };

        const auto removeOrdered = [this](const fleet::Command& c)
        {
            return orderedAway(c);
        };

        const auto openDesk = [this](const fleet::Command& c, const fleet::ApprovedBy& by, std::string* said)
        {
            return orderedDesk(c, by, said);
        };

        m_commands->run({ checkNow, setPaused, installOrderedNow, goBackOrdered, removeOrdered, openDesk });
    }

    m_commands->runTasks();
    m_commands->tellPeople();
}

Commands::Outcome Engine::orderedDesk(const fleet::Command& c, const fleet::ApprovedBy& by, std::string* said)
{
    const auto relay = [this](const std::string& session, const base::Json& body, int* status, base::Json* answer)
    {
        return m_membership->relay(session, body, status, answer);
    };

    Desk::End end = Desk(m_host, m_config.desktop, m_state, scopeId(), m_membership->signing())
                        .run(c, by, m_membership->ticket(c.desktop.session), relay);
    *said = std::move(end.detail);

    return { end.outcome, end.code };
}

// As a person here would, but for what the command says itself: the licence, and whether it may come at any time.
Commands::Outcome Engine::ordered(const fleet::Command& c)
{
    using Outcome = Commands::Outcome;
    std::string why;
    const bool chosen = !managed(c.product);

    if (chosen && !m_catalogue->grant(c.product) && !check(&why))
    {
        return { "failed", "check" }; // it may just have been published
    }

    if (chosen && !m_catalogue->find(c.product))
    {
        return { "refused", "no-product" };
    }

    const auto grant = chosen ? m_catalogue->grant(c.product) : std::nullopt;

    if (chosen && !grant)
    {
        return { "refused", "not-granted" };
    }

    if (chosen && grant->kind != Grant::Kind::Release)
    {
        return { "refused", "system-package" };
    }

    if (!c.overrideWindow && held())
    {
        return { "refused", "held" };
    }

    if (!c.acceptLicense.empty())
    {
        m_accepted[c.product] = c.acceptLicense;
        m_offers.clear();
    }

    if (chosen && !choose(c.product, true, &why))
    {
        return { "failed", "state" };
    }

    const Outcome end = installOrdered(c);

    dropFailedChoices();
    return end;
}

Commands::Outcome Engine::installOrdered(const fleet::Command& c)
{
    using Outcome = Commands::Outcome;
    std::string why;

    if ((m_offers.empty() || !m_offers.count(c.product)) && !check(&why))
    {
        return { "failed", "check" };
    }

    const Product* product = m_config.product(c.product);
    const Offer offer = m_offers[c.product];

    if (offer.kind == Offer::Kind::Current)
    {
        const auto& installed = m_state.products[c.product].installed;

        return installed && (c.version.empty() || installed->toString() == c.version) ? Outcome{ "applied", "" }
                                                                                      : Outcome{ "failed", "install" };
    }

    if (offer.kind == Offer::Kind::Waiting && !c.overrideWindow)
    {
        return { "refused", "held" };
    }

    const bool may = offer.kind == Offer::Kind::Ready || offer.kind == Offer::Kind::Waiting;
    if (!may || (!c.version.empty() && offer.version->toString() != c.version))
    {
        return { "failed", "install" };
    }

    if (offer.attended())
    {
        return { "refused", "attended" };
    }

    if (!run(*product, offer, &why))
    {
        return { "failed", "install" };
    }

    return m_handedOver ? Outcome{ "", offer.version->toString() }
                        : Outcome{ "applied", "" }; // the new client says whether it is there
}

Commands::Outcome Engine::orderedBack(const fleet::Command& c)
{
    std::string why;

    if (!m_config.product(c.product))
    {
        return { "refused", "no-product" };
    }

    if (m_offers.empty() && !check(&why))
    {
        return { "failed", "check" };
    }

    const auto& previous = m_state.products[c.product].previous;
    if (!c.version.empty() && (!previous || previous->toString() != c.version))
    {
        return { "failed", "rollback" };
    }

    return rollBack(c.product, &why) ? Commands::Outcome{ "applied", "" } : Commands::Outcome{ "failed", "rollback" };
}

std::string Engine::readyReason(const Product& product, const Offer& offer) const
{
    const std::string why = gate(product, offer).reason;

    return why.empty() ? "approval" : why; // it was tried before, skipped, or updates are paused: a person decides
}

// As the server takes it: one line of UTF-8, 100 characters at most. A name in this system's own letters that is no
// UTF-8 loses those.
std::string Engine::reportedName(const std::string& name, Charset::Name charset)
{
    std::string plain;

    for (const char c : Charset::toUtf8(name, charset))
    {
        if (static_cast<unsigned char>(c) >= 0x20 && c != 0x7F)
        {
            plain += c;
        }
    }

    return base::Text::trimmed(base::Text::leftUtf16(plain, 100));
}

// Its texts are in this system's own letters.
ComputerDetails Engine::details() const
{
    ComputerDetails details = m_host.details();
    details.name = m_host.machineName();
    details.system = m_host.systemName();

    for (std::string* text :
    {
        &details.name, &details.maker, &details.model, &details.serial, &details.system, &details.processor,
        &details.user
    })
    {
        *text = reportedName(*text, m_host.charset());
    }

    return details;
}

DiskReport Engine::disks() const
{
    DiskReport out;

    for (const Host::Volume& v : m_host.volumes())
    {
        out.add(reportedName(v.shown, m_host.charset()), v.system, v.totalGb, v.usedGb);
    }

    return out;
}

// No names of people or files but with report.details, and the computer's own only with report.identify: as the agent's
// reports.
base::Json Engine::about() const
{
    using base::Json;
    Json all = Json::Array{};
    Json groups = Json::Array{};
    const std::string machine = scopeId();

    for (const std::string& group : m_config.hostGroups)
    {
        groups.push(group);
    }

    if (m_config.report.state)
    {
        all.push(trustReport());
    }

    Json products = productsReport();

    if (m_config.report.software)
    {
        all.push(softwareReport());
    }

    if (m_config.report.state)
    {
        all.push(stateReport(std::move(products), groups));
    }

    Json disks = Json().set("type", "disks").set("machine", machine); // without a report the server forgets what it had

    if (m_config.report.disks)
    {
        disks.set("report", this->disks().toJson());
    }

    all.push(std::move(disks));

    if (m_host.system())
    {
        // while something of it is kept, as the agent
        Json system = Json().set("type", "system").set("machine", machine);

        if (const auto how = Json::parse(m_state.system))
        {
            system.set("report", *how);
        }

        all.push(std::move(system));
    }

    if (m_config.report.telemetry)
    {
        all.push(telemetryReport(groups));
    }

    return all;
}

base::Json Engine::trustReport() const
{
    using base::Json;
    Json trust = Json()
                     .set("type", "trust")
                     .set("machine", scopeId())
                     .set("root", KeyFingerprint::of(m_trust.root()))
                     .set("serial", m_trust.serial());

    if (m_state.policies.lastSerial() >= 0)
    {
        trust.set("policy", m_state.policies.lastSerial());
    }

    if (!m_trustRefused.empty())
    {
        trust.set("problem", "refused");
    }

    return trust;
}

base::Json Engine::productsReport() const
{
    using base::Json;
    Json products = Json::Array{};

    for (const Product& product : m_config.products)
    {
        const auto known = m_state.products.find(product.name);
        Json about = Json()
                         .set("product", product.name)
                         .set("channel", product.channel)
                         .set("install_mode", product.automatic ? "auto" : "ask")
                         .set("delivery", "vendor");

        about.set("installed", known != m_state.products.end() && known->second.installed
                                   ? known->second.installed->toString()
                                   : std::string());

        const auto offer = m_offers.find(product.name);
        const bool waits = offer != m_offers.end() && offer->second.kind == Offer::Kind::Waiting;
        if (offer != m_offers.end() && (waits || offer->second.kind == Offer::Kind::Ready))
        {
            about.set("ready", offer->second.version->toString())
                .set("ready_reason", waits                      ? "scheduled"
                                     : offer->second.attended() ? "attended"
                                                                : readyReason(product, offer->second));
        }

        products.push(std::move(about));
    }

    return products;
}

base::Json Engine::stateReport(base::Json products, const base::Json& groups) const
{
    using base::Json;
    Json state = Json()
                     .set("type", "state")
                     .set("machine", scopeId())
                     .set("platform", platform())
                     .set("agent", kVersion.toString())
                     .set("products", std::move(products))
                     .set("host_groups", groups);

    if (const std::string name =
            m_config.report.identify ? reportedName(m_host.machineName(), m_host.charset()) : std::string();
        !name.empty())
    {
        state.set("hostname", name);
    }

    if (m_config.report.details)
    {
        state.set("computer", details().toJson());
    }

    return state;
}

base::Json Engine::telemetryReport(const base::Json& groups) const
{
    using base::Json;
    Json facts = Json().set("agent.version", kVersion.toString()).set("agent.old_system", true);

    if (const std::string systemVersion = m_host.systemVersion(); !systemVersion.empty())
    {
        facts.set("os.version", systemVersion);
    }

    return Json()
        .set("type", "telemetry")
        .set("machine", scopeId())
        .set("platform", platform())
        .set("agent", kVersion.toString())
        .set("check_interval_minutes", 24 * 60)
        .set("facts", std::move(facts))
        .set("host_groups", groups);
}

void Engine::tellEnd(const Product& product, const Attempt& a, const std::string& from)
{
    if (!m_membership || !m_config.report.state ||
        (a.result != Attempt::Result::Installed && a.result != Attempt::Result::Failed))
    {
        return;
    }

    const bool ok = a.result == Attempt::Result::Installed;
    const auto older = Version::parse(from);
    base::Json json = base::Json()
                          .set("machine", scopeId())
                          .set("platform", platform())
                          .set("agent", kVersion.toString())
                          .set("product", product.name)
                          .set("from", from);

    json.set("version", a.version.toString())
        .set("channel", product.channel)
        .set("kind", from.empty() ? "install" : "update")
        .set("automatic", m_automatic);
    json.set("outcome", ok ? "succeeded" : "failed")
        .set("rollback", older && *older > a.version)
        .set("ts", base::Time::toIso(a.at));

    if (!ok)
    {
        json.set("error_code", "install");
    }

    m_state.report(json.dump());
}

const Version& Engine::version()
{
    return kVersion;
}

// What is installed of this client is what runs, whatever was meant to be there by now.
void Engine::settleSelf(const Product& product)
{
    ProductState& state = m_state.products[product.name];
    std::string why;
    const bool missed = state.last.result == Attempt::Result::Started ||
                        (state.last.result == Attempt::Result::Installed && state.last.version != kVersion);

    if (state.installed == kVersion && !missed)
    {
        return;
    }

    if (state.installed != kVersion)
    {
        state.installedAt.reset();
    }

    state.installed = kVersion;

    if (missed && state.last.version != kVersion)
    {
        remember(product, Attempt::Result::Failed, state.last.version, "The new version was not installed", &why);
    }
    else
    {
        remember(product, Attempt::Result::Installed, kVersion, {}, &why);
    }
}

// The computer stopped while a package was being installed: it is as it was before, and a person decides what is next.
void Engine::settle()
{
    std::string trouble;
    std::string why;
    const bool cutOff = Setup(m_host, m_folder).recover(&trouble);
    std::vector<Product> leaving; // what the settings no longer name can be among them

    for (const auto& [name, p] : m_state.products)
    {
        if (p.removing)
        {
            leaving.push_back({});
            leaving.back().name = name;
        }
    }

    for (const Product& p : leaving)
    {
        settleRemoval(p, trouble);
    }

    for (const Product& p : m_config.products)
    {
        if (p.self && !m_takesOver && !cutOff)
        {
            settleSelf(p);
        }
    }

    for (const Product& p : m_config.products)
    {
        if (!cutOff)
        {
            return;
        }

        const Attempt last = m_state.products[p.name].last;
        if (last.result == Attempt::Result::Started)
        {
            remember(p, Attempt::Result::Failed, last.version,
                     trouble.empty() ? "Interrupted and rolled back" : "Interrupted. " + trouble, &why);
        }
    }
}

bool Engine::check(std::string* why)
{
    m_offers.clear();
    m_policy.reset();

    // Read before the trust file and checked after it: whoever replaces both puts the trust file there first.
    const auto file = Release::policy(m_host, m_config);

    m_nothingYet = !file && awaitsFirstPolicy(file.error().message);

    if (!file)
    {
        *why = m_nothingYet ? "The fleet has published nothing yet" : file.error().message;

        return false;
    } // a server that is not there is not asked twice

    const std::string trust = followTrust();
    std::string signer;
    std::string bad = m_trust.verifyPolicy(file->bytes, file->signature, scopeId(), m_host.now(), &signer);

    if (!bad.empty())
    {
        *why = m_config.policyPath + ": " + bad + (trust.empty() ? "" : " (" + trust + ")");

        return false;
    }

    auto policy = Policy::fromJson(file->bytes, &bad);

    if (!policy)
    {
        *why = "The policy is invalid: " + bad;

        return false;
    }

    *why = acceptPolicy(*policy, base::Crypto::sha256Hex(file->bytes), signer);
    if (!why->empty())
    {
        return false;
    }

    m_policy = std::move(policy);
    m_catalogueTrouble = m_catalogue->fetch();

    for (const Product& p : m_config.products)
    {
        m_offers[p.name] = offerFor(*m_policy, p);
    }

    noteOffers();
    return true;
}

// The fleet's own server has no policy, and this computer never had one: a new fleet, not a fault. As
// AgentEngine::awaitsFirstPolicy.
bool Engine::awaitsFirstPolicy(const std::string& why) const
{
    const auto& fleet = m_config.report.server;

    return fleet && m_config.updates.web() && m_config.updates.server() == fleet->server() &&
           m_config.updates.port() == fleet->port() && m_state.policies.lastSerial() < 0 &&
           why.find(Download::kMissing) != std::string::npos;
}

void Engine::noteOffers()
{
    State next = m_state;
    bool changed = false;

    for (const auto& [name, offer] : m_offers)
    {
        const bool open = offer.kind == Offer::Kind::Ready || offer.kind == Offer::Kind::Waiting;
        if (!open || next.products[name].offered == offer.version)
        {
            continue;
        }

        next.products[name].offered = offer.version;
        next.products[name].since = m_host.now();
        changed = true;
    }

    std::string why; // not kept: the clock starts at a later check
    if (changed)
    {
        save(std::move(next), &why);
    }
}

bool Engine::save(State next, std::string* why)
{
    if (!m_file.save(next, why))
    {
        return false;
    }

    m_state = std::move(next);
    return true;
}

std::string Engine::scopeId() const
{
    return MachineKey::idFor(m_config.rootKey, machineId());
}

std::string Engine::followTrust()
{
    const auto file = Release::trust(m_host, m_config);

    if (!file)
    {
        return m_trust.file() ? std::string() : file.error().message; // the one known goes on being good
    }

    Trust next = m_trust;
    std::string why;
    const std::string roots =
        m_trust.rootSigned(file->bytes, file->signature) ? std::string() : Release::roots(m_host, m_config);
    const auto taken = next.take(file->bytes, file->signature, &why, roots);

    m_trustRefused = taken == Trust::Taken::Refused ? why : std::string();

    if (taken == Trust::Taken::Refused)
    {
        return why;
    }

    if (taken == Trust::Taken::Same)
    {
        return {};
    }

    State state = m_state;
    state.trust = next.toJson();

    if (!save(std::move(state), &why))
    {
        return why; // not remembered, not used
    }

    m_trust = std::move(next);
    m_catalogue->judge(); // whoever let software in may have left
    return {};
}

// Someone who can only put an old, still correctly signed policy in the folder gets no further than this.
std::string Engine::acceptPolicy(const Policy& policy, const std::string& sha256, const std::string& signer)
{
    const std::string why = policy.refusal(m_config.minPolicySerial, m_host.now());
    if (!why.empty())
    {
        return why;
    }

    const auto save = [this](std::string* w)
    {
        return m_file.save(m_state, w);
    };

    return m_state.policies.admit({ "Policy " + std::to_string(policy.serial), policy.serial, sha256, signer }, m_trust,
                                  scopeId(), save);
}

base::Result<Manifest> Engine::manifest(const Product& product, const Version& version) const
{
    const auto check = [this](const Release::Signed& f)
    {
        return m_trust.verifyRelease(f.bytes, f.signature, scopeId(), m_host.now());
    };

    return Release::manifest(m_host, m_config, product, version, check);
}

// As AgentEngine::resolved: an older version only where a person allowed it.
Resolution Engine::resolved(const Policy& policy, const ResolveContext& ctx) const
{
    const auto gone = m_state.had.find(ctx.product);
    const auto had = ctx.installed || gone == m_state.had.end() ? ctx.installed : std::optional<Version>(gone->second);

    return GoingBack(m_trust, policy, m_state.policies.newestBy(), scopeId(), m_host.now())
        .check(policy.resolve(ctx), ctx, had);
}

std::vector<std::string> Engine::ownGroups() const
{
    return m_config.own.empty() ? m_config.hostGroups : ResolveContext::groupsIn(m_config.own);
}

ResolveContext Engine::contextOf(const Product& product) const
{
    ResolveContext context
    {
        product.name,
        product.channel,
        m_host.platform(),
        machineId(),
        m_config.hostGroups,
        {},
        ownGroups()
    };

    if (const auto known = m_state.products.find(product.name); known != m_state.products.end())
    {
        context.installed = known->second.installed;
    }

    return context;
}

Engine::Offer Engine::offerFor(const Policy& policy, const Product& product) const
{
    const ResolveContext ctx = contextOf(product);
    const Resolution resolution = resolved(policy, ctx);
    using Action = Resolution::Action;

    if (resolution.needsPerson)
    {
        return
        {
            Offer::Kind::Refused,
            resolution.target,
            "The publisher goes back to " + resolution.target->toString() + ". An administrator has to allow it",
            {}
        };
    }

    if (resolution.action == Action::Blocked)
    {
        return { Offer::Kind::Refused, resolution.target, resolution.reason, {} };
    }

    if (resolution.action == Action::Downgrade)
    {
        return backTo(product, *resolution.target);
    }

    if (resolution.action == Action::None)
    {
        return { Offer::Kind::Current, {}, ctx.installed ? std::string() : resolution.reason, {} };
    }

    return offerOf(policy, product, ctx, resolution);
}

Engine::Offer Engine::offerOf(const Policy& policy, const Product& product, const ResolveContext& ctx,
                              const Resolution& resolution) const
{
    const auto manifest = this->manifest(product, *resolution.target);

    if (!manifest)
    {
        return { Offer::Kind::Refused, resolution.target, manifest.error().message, {} };
    }

    bool settings = false;
    if (const std::string why = refusal(*manifest, product, &settings); !why.empty())
    {
        return { Offer::Kind::Refused, resolution.target, why, {}, {}, settings };
    }

    if (ctx.installed && !manifest->upgradeFrom.contains(*ctx.installed))
    {
        return { Offer::Kind::Refused, resolution.target, "Cannot be installed over " + ctx.installed->toString(), {} };
    }

    const Artifact& artifact = *manifest->artifactFor(platformOf(product));
    Offer offer
    {
        Offer::Kind::Ready,
        resolution.target,
        {},
        artifact,
        manifest->notesMarkdown
    };

    const PolicyTarget target = PolicyTarget::of(policy, ctx, resolution);

    offer.forceAfterHours = target.forceAfterHours;
    offer.floor = target.floor;
    offer.until = target.waitsUntil(m_host.now());

    if (!offer.until)
    {
        return offer;
    }

    offer.kind = Offer::Kind::Waiting;
    offer.reason = "Not before " + when(*offer.until);
    return offer;
}

Engine::Offer Engine::backTo(const Product& product, const Version& version) const
{
    Offer older = exactly(product, version);

    const Offer current = exactly(product, *m_state.products.at(product.name).installed, For::Leaving);
    const std::string why = older.kind == Offer::Kind::Ready ? uninstallRefusal(product, current, older) : older.reason;
    if (!why.empty())
    {
        return
        {
            Offer::Kind::Refused,
            version,
            "The publisher goes back to " + version.toString() + ". " + why,
            {},
            {},
            older.settings
        };
    }

    older.back = true;
    return older;
}

// For going back and installing again: a person's choice, but never of a version the publisher recalled. For::Leaving:
// it is only asked how that version goes away, and a recalled one should.
Engine::Offer Engine::exactly(const Product& product, const Version& version, For what) const
{
    const auto refused = [&](std::string why)
    {
        return Offer
        {
            Offer::Kind::Refused,
            version,
            std::move(why),
            {}
        };
    };

    const ProductPolicy* policy = m_policy ? m_policy->product(product.name) : nullptr;

    if (!policy)
    {
        return refused("The publisher's list does not have " + product.name);
    }

    if (what != For::Leaving && policy->isRecalled(version))
    {
        return refused(version.toString() + " was recalled by its publisher");
    }

    const auto manifest = this->manifest(product, version);

    if (!manifest)
    {
        return refused(manifest.error().message);
    }

    bool settings = false;
    if (const std::string why = refusal(*manifest, product, &settings, what); !why.empty())
    {
        Offer no = refused(why);
        no.settings = settings;

        return no;
    }

    Offer offer
    {
        Offer::Kind::Ready,
        version,
        {},
        *manifest->artifactFor(platformOf(product)),
        manifest->notesMarkdown
    };

    offer.undoable = manifest->undoAllowed;
    offer.olderToo = manifest->downgradeAllowed;
    return offer;
}

std::string Engine::platformOf(const Product& product) const
{
    return product.self ? OwnInstaller::platform(m_host) : m_host.platform();
}

// Windows Installer would undo what an Updraft package changed in its files.
std::string Engine::selfRefusal(const Artifact& artifact) const
{
    if (artifact.external())
    {
        return "Updraft itself must come as an Updraft package";
    }

    if (m_host.program().empty())
    {
        return "This client cannot replace itself";
    }

    const bool msi = Paths::extension(artifact.asset) == ".msi";

    if (msi != m_host.cameByMsi())
    {
        return msi ? "This client did not come by an .msi" : "Updraft came by an .msi here: a newer .msi updates it";
    }

    return msi && !Files::exists(m_host, OwnInstaller(m_host, m_folder).file(kVersion))
               ? "The .msi of this version is not here to go back to. Install a newer .msi by hand"
               : std::string();
}

std::string Engine::refusal(const Manifest& m, const Product& product, bool* settings, For what) const
{
    if (m.minAgent && *m.minAgent > kVersion)
    {
        return "Needs Updraft " + m.minAgent->toString();
    }

    const Artifact* artifact = m.artifactFor(platformOf(product));

    if (!artifact)
    {
        return "Not made for this system (" + platformOf(product) + ")";
    }

    if (const std::string why = product.self ? selfRefusal(*artifact) : std::string(); !why.empty())
    {
        return why;
    }

    if (!product.healthCheck.empty() && !m_host.tellsHowItEnded(product.healthCheck[0]))
    {
        return "This system cannot run the health check in the settings";
    }

    if (!artifact->external())
    {
        if (!m_host.computer())
        {
            return "Updraft packages cannot be installed on this system";
        }

        if (!artifact->url.empty() || !Paths::validName(artifact->asset))
        {
            return "The file's name cannot be used here";
        }

        return what == For::Leaving ? std::string() : grantRefusal(*artifact, product, settings, what);
    }

    Address vendor;
    if (const std::string why = artifact->url.empty() ? std::string() : vendorAddress(*artifact, &vendor); !why.empty())
    {
        return why;
    }

    const std::string name = fileName(*artifact);

    if (!Paths::validName(name))
    {
        return "The file's name cannot be used here";
    }

    if (artifact->installer->signer && !m_host.checksSigner(*artifact->installer->signer, Paths::extension(name)))
    {
        return "The vendor's signature cannot be checked here";
    }

    const std::string system = m_host.refusal(*artifact->installer, Paths::extension(name));
    if (!system.empty())
    {
        return system;
    }

    return what == For::Leaving ? std::string() : grantRefusal(*artifact, product, settings, what);
}

std::string Engine::fileName(const Artifact& a)
{
    return a.url.empty() ? a.asset : a.url.substr(a.url.rfind('/') + 1);
}

// A file that stays on the vendor's server, named by its address, size and SHA-256.
std::string Engine::vendorAddress(const Artifact& a, Address* from) const
{
    if (!m_host.speaksHttps())
    {
        return "The vendor's web address cannot be used here: publish the file itself";
    }

    std::string why;
    const auto address = Address::parse(a.url, m_host.paths(), &why, true);

    if (!address || address->kind() != Address::Kind::Https)
    {
        return "The vendor's web address cannot be used here";
    }

    *from = *address;

    return {};
}

bool Engine::install(const std::string& name, std::string* why)
{
    const Product* product = m_config.product(name);

    if (!product)
    {
        *why = name + " is not in the settings";

        return false;
    }

    const auto it = m_offers.find(name);

    if (it == m_offers.end())
    {
        *why = "Not checked yet";

        return false;
    }

    const Offer offer = it->second;

    if (offer.kind == Offer::Kind::Ready)
    {
        return run(*product, offer, why);
    }

    *why = offer.kind == Offer::Kind::Current ? name + " is up to date" : offer.reason;

    return false;
}

InstallGate::Result Engine::gate(const Product& product, const Offer& offer) const
{
    const auto it = m_state.products.find(product.name);
    const ProductState state = it == m_state.products.end() ? ProductState{} : it->second;
    const bool chosen = state.later && offer.version && state.later->version == *offer.version;
    InstallGate::Inputs in;
    in.now = m_host.now();
    in.publisherNext = offer.until;
    in.automatic = product.automatic;
    in.approved = chosen;

    if (chosen)
    {
        in.chosen = state.later->at;
    }

    in.since = state.since;
    in.floor = offer.floor;
    in.forceAfterHours = offer.forceAfterHours;
    in.schedule = product.schedule.empty() ? &m_config.schedule : &product.schedule;
    in.window = &m_config.window;
    return InstallGate::decide(in);
}

// A version that was tried before, however it ended, waits for a person; so does an installer that asks questions.
bool Engine::due(const Product& product) const
{
    const auto found = m_offers.find(product.name);

    if (m_state.paused || found == m_offers.end() || found->second.kind != Offer::Kind::Ready ||
        found->second.attended())
    {
        return false;
    }

    const Offer& offer = found->second;
    const auto it = m_state.products.find(product.name);

    if (it == m_state.products.end())
    {
        return gate(product, offer).reason.empty();
    }

    const ProductState& state = it->second;

    if (state.skipped == offer.version)
    {
        return false;
    }

    const bool tried = state.last.result != Attempt::Result::None && state.last.version == *offer.version;
    const bool chosen = state.later && state.later->version == *offer.version;

    return (!tried || chosen) && gate(product, offer).reason.empty();
}

void Engine::installAutomatic()
{
    followAssigned();

    std::vector<const Product*> all;

    for (const Product& p : m_config.products)
    {
        if (due(p))
        {
            all.push_back(&p);
        }
    }

    m_automatic = true;
    installThese(all);
    m_automatic = false;
}

void Engine::installThese(const std::vector<const Product*>& all)
{
    m_step.of = int(all.size());

    for (const Product* p : all)
    {
        std::string why; // kept in the state, where status() reads it

        run(*p, Offer(m_offers[p->name]), &why);
        ++m_step.number;
    }

    m_step = {};
    m_host.step(m_step);
}

// Of one package, fetching it is a bit less than half of the way, and installing it the other.
void Engine::say(const std::string& what, const Product& product, const Offer& offer) const
{
    constexpr int kFetched = 45;
    constexpr int kChecked = 55;
    Step step = m_step;

    if (what == "Installing")
    {
        step.from = kChecked;
    }
    else if (what == "Checking")
    {
        step.from = kFetched, step.to = kChecked;
    }
    else
    {
        step.to = kFetched;
    }

    m_host.step(step);
    m_host.working(what + " " + product.name + " " + offer.version->toString());
}

bool Engine::known(const std::string& product, std::string* why) const
{
    if (!m_config.product(product))
    {
        *why = product + " is not in the settings";

        return false;
    }

    if (!m_offers.count(product))
    {
        *why = "Not checked yet";

        return false;
    }

    return true;
}

bool Engine::pause(bool paused, std::string* why)
{
    State next = m_state;
    next.paused = paused;

    return save(std::move(next), why);
}

bool Engine::skip(const std::string& product, std::string* why)
{
    if (!known(product, why))
    {
        return false;
    }

    const Offer& offer = m_offers[product];

    if (offer.kind != Offer::Kind::Ready && offer.kind != Offer::Kind::Waiting)
    {
        *why = "There is nothing to skip";

        return false;
    }

    State next = m_state;
    next.products[product].skipped = offer.version;

    next.products[product].later.reset();
    return save(std::move(next), why);
}

bool Engine::offerAgain(const std::string& product, std::string* why)
{
    if (!m_config.product(product))
    {
        *why = product + " is not in the settings";

        return false;
    }

    State next = m_state;

    next.products[product].skipped.reset();
    return save(std::move(next), why);
}

std::optional<base::TimePoint> Engine::laterTime(const std::string& text, base::TimePoint now, std::string* why)
{
    std::string iso = Text::trimmed(text);

    if (const std::size_t space = iso.find(' '); space != std::string::npos)
    {
        iso[space] = 'T';
    }

    const auto at = iso.size() == 16 ? InstallSchedule::parseTime(iso) : std::nullopt;
    if (!at)
    {
        *why = "Write it like 2026-12-20 02:00";
    }
    else if (*at <= now)
    {
        *why = "That time has passed";
    }
    else if (*at > now + std::chrono::hours(24 * 366))
    {
        *why = "That is more than a year away";
    }
    else
    {
        return at;
    }

    return std::nullopt;
}

bool Engine::later(const std::string& product, const std::string& when, std::string* why)
{
    if (!known(product, why))
    {
        return false;
    }

    const Offer& offer = m_offers[product];

    if (offer.kind != Offer::Kind::Ready && offer.kind != Offer::Kind::Waiting)
    {
        *why = "There is nothing to install";

        return false;
    }

    if (offer.attended())
    {
        *why = "It asks questions: install it while somebody is here";

        return false;
    }

    Later later
    {
        *offer.version,
        {}
    };

    if (when == "window")
    {
        const Product& otherProduct = *m_config.product(product);
        if (otherProduct.schedule.empty() && m_config.schedule.empty() && !m_config.window.enabled)
        {
            *why = "The settings have no maintenance_window or install_schedule";

            return false;
        }
    }
    else
    {
        later.at = laterTime(when, m_host.now(), why);

        if (!later.at)
        {
            return false;
        }
    }

    State next = m_state;
    next.products[product].later = later;

    next.products[product].skipped.reset();
    return save(std::move(next), why);
}

bool Engine::setChannel(const std::string& product, const std::string& channel, std::string* why)
{
    if (!known(product, why))
    {
        return false;
    }

    const ProductPolicy* policy = m_policy->product(product);
    if (!policy || !policy->channels.count(channel))
    {
        *why = "There is no channel \"" + channel + "\"";

        return false;
    }

    State next = m_state;
    next.products[product].channel = channel;

    next.products[product].later.reset();

    if (!save(std::move(next), why))
    {
        return false;
    }

    const auto hasName = [&](const Product& x)
    {
        return x.name == product;
    };

    Product& found = *std::find_if(m_config.products.begin(), m_config.products.end(), hasName);
    found.channel = channel;

    m_offers[product] = offerFor(*m_policy, found);
    noteOffers();
    return true;
}

std::string Engine::uninstallRefusal(const Product& product, const Offer& current, const Offer& older) const
{
    if (current.kind != Offer::Kind::Ready)
    {
        return current.reason;
    }

    const Artifact& artifact = current.artifact;

    if (!artifact.external() && !older.artifact.external())
    {
        return {}; // a package clears away what the other one left
    }

    if (m_host.replaces(Paths::extension(fileName(artifact))))
    {
        return {};
    }

    const std::string why =
        artifact.external() ? uninstallerRefusal(*artifact.installer) : "The publisher names no way to uninstall it";

    return why.empty() ? why
                       : why + ": remove " + product.name + " " + current.version->toString() +
                             " by hand, then install the older version";
}

std::string Engine::uninstallerRefusal(const InstallerSpec& spec) const
{
    if (!spec.uninstall || spec.uninstall->program.empty())
    {
        return "The publisher names no way to uninstall it";
    }

    const std::string program = Text::replaceAll(spec.uninstall->program, "{root}", spec.root);

    if (!m_host.tellsHowItEnded(program))
    {
        return "This system cannot tell how an uninstaller ended";
    }

    if (!m_host.paths().absolute(program))
    {
        return "Its uninstaller has no full path";
    }

    return Text::join(spec.uninstall->args, " ").find("{file}") == std::string::npos
               ? ""
               : "Its uninstaller needs the installer, which is not kept here";
}

std::string Engine::runUninstaller(const InstallerSpec& spec, const Version& version) const
{
    RunRequest request;
    request.file = Text::replaceAll(spec.uninstall->program, "{root}", spec.root);
    request.folder = m_host.paths().join(m_folder, "work");
    request.args = spec.uninstall->args;

    for (std::string& a : request.args)
    {
        a = Text::replaceAll(a, "{root}", spec.root);
    }

    request.timeoutSeconds = spec.timeoutMinutes * 60;
    m_host.working("Removing " + version.toString());

    const RunResult result = m_host.runInstalled(request);

    if (result.end == RunResult::End::Exited &&
        (Words::has(spec.successCodes, result.exitCode) || Words::has(spec.rebootCodes, result.exitCode)))
    {
        return {};
    }

    if (result.end == RunResult::End::Exited)
    {
        return "Its uninstaller ended with code " + std::to_string(result.exitCode);
    }

    return result.error.empty() ? "Its uninstaller did not finish" : "Its uninstaller: " + result.error;
}

// The older one is fetched and checked before anything is removed.
bool Engine::rollBack(const std::string& name, std::string* why, bool byItself)
{
    if (!known(name, why))
    {
        return false;
    }

    const Product& product = *m_config.product(name);
    const ProductState before = m_state.products[name];

    if (!before.installed || !before.previous || !(*before.previous < *before.installed))
    {
        *why = "There is no earlier version to go back to";

        return false;
    }

    const Offer older = exactly(product, *before.previous, For::Back);

    if (older.kind != Offer::Kind::Ready)
    {
        *why = older.reason;

        return false;
    }

    if (*why = byItself || older.olderToo ? std::string() : undoRefusal(product, before); !why->empty())
    {
        return false;
    }

    return goBack(product, older, true, why);
}

std::string Engine::undoRefusal(const Product& product, const ProductState& p) const
{
    const Offer leaving = exactly(product, *p.installed, For::Leaving);

    if (leaving.kind != Offer::Kind::Ready)
    {
        return leaving.reason; // nobody can say then whether it lets people go back
    }

    return UndoRule::refusal(
        { *p.installed, *p.previous, p.previous, leaving.undoable, p.installedAt, m_config.undoWindowHours },
        m_host.now());
}

bool Engine::goBack(const Product& product, const Offer& older, bool chosen, std::string* why)
{
    const Version leaving = *m_state.products[product.name].installed;
    const Offer current = exactly(product, leaving, For::Leaving);
    std::string file;
    *why = uninstallRefusal(product, current, older);

    if (why->empty())
    {
        *why = fetch(product, older, &file);
    }

    if (!why->empty())
    {
        return false;
    }

    const bool vendor =
        current.artifact.external() &&
        !m_host.replaces(Paths::extension(fileName(current.artifact))); // else the older one takes its place
    if (*why = vendor ? runUninstaller(*current.artifact.installer, leaving) : std::string(); !why->empty())
    {
        std::string unsaved;

        remember(product, Attempt::Result::Failed, chosen ? leaving : *older.version,
                 "Could not be rolled back: " + *why, &unsaved);
        return false;
    }

    State next = m_state;
    ProductState& state = next.products[product.name];

    if (chosen)
    {
        state.skipped = leaving;
    }

    state.later.reset();

    if (older.artifact.external())
    {
        // the newer one is gone; a package takes its place in one step
        next.had[product.name] = leaving;
        state.previous.reset();
        state.installed.reset();
        state.installedAt.reset();
        state.installer.clear();
    }

    if (!save(std::move(next), why))
    {
        return false;
    }

    Product plain = product;

    plain.healthCheck.clear(); // the way out is never blocked by it

    const bool done = execute(plain, older, file, why);

    m_offers[product.name] = offerFor(*m_policy, product);
    return done;
}

bool Engine::reinstall(const std::string& name, std::string* why)
{
    if (!known(name, why))
    {
        return false;
    }

    const Product& product = *m_config.product(name);
    const auto installed = m_state.products[name].installed;

    if (!installed)
    {
        *why = name + " is not installed";

        return false;
    }

    const Offer again = exactly(product, *installed);

    if (again.kind != Offer::Kind::Ready)
    {
        *why = again.reason;

        return false;
    }

    const Offer offered = m_offers[name];
    const bool done = run(product, again, why);

    m_offers[name] = offered; // a newer one is still on offer
    return done;
}

void Engine::installAll()
{
    std::vector<const Product*> all;

    for (const Product& p : m_config.products)
    {
        const Offer& offer = m_offers[p.name];
        const bool skipped = m_state.products[p.name].skipped == offer.version;
        if (!skipped && offer.kind == Offer::Kind::Ready && !offer.attended())
        {
            all.push_back(&p);
        }
    }

    installThese(all);
}

bool Engine::remember(const Product& product, Attempt::Result result, const Version& version,
                      const std::string& message, std::string* why)
{
    ProductState& state = m_state.products[product.name];
    const std::string from = state.installed ? state.installed->toString() : std::string();

    state.last =
    {
        result, version, m_host.now(), Charset::toUtf8(message, m_host.charset())
    }; // it may be the system's own words

    if (result == Attempt::Result::Installed)
    {
        if (state.installed && *state.installed != version)
        {
            state.previous = state.installed;
        }

        state.installed = version;
        state.installedAt = m_host.now();
        state.skipped = state.skipped == version ? std::nullopt : state.skipped;
    }

    if (state.later && state.later->version == version)
    {
        state.later.reset();
    }

    if (result != Attempt::Result::Started)
    {
        m_state.ended(product.name, state.last);
    }

    tellEnd(product, state.last, from);
    return m_file.save(m_state, why);
}

std::string Engine::fetch(const Product& product, const Offer& offer, std::string* file) const
{
    const Paths paths = m_host.paths();
    const std::string work = paths.join(m_folder, "work");

    if (!m_host.makeFolder(work))
    {
        return "Cannot create " + work;
    }

    // a short name of our own: COMMAND.COM cannot start a long one
    *file = paths.join(work, "package" + Paths::extension(fileName(offer.artifact)));

    if (m_takesOver && Files::matches(m_host, *file, offer.artifact.size, offer.artifact.sha256))
    {
        return {}; // the client before fetched it
    }

    m_host.remove(*file);
    say(m_config.updates.kind() == Address::Kind::Folder ? "Copying" : "Downloading", product, offer);

    std::string why;
    Address from;

    if (offer.artifact.url.empty())
    {
        from = Release::folder(m_config, product, *offer.version).under(offer.artifact.asset);
    }
    else if (why = vendorAddress(offer.artifact, &from); !why.empty())
    {
        return why;
    }

    if (!offer.artifact.url.empty())
    {
        const auto servers = InstallPermit::servers(permitFacts(offer.artifact, product));

        if (servers.empty())
        {
            return "Not allowed for this computer: nobody named a server for its download"; // none would mean any
        }

        from.stayOn(servers);
    }

    return Files::copyChecked(m_host, from, *file, offer.artifact.size, offer.artifact.sha256, &why) ? std::string()
                                                                                                     : why;
}

bool Engine::run(const Product& product, const Offer& offer, std::string* why)
{
    std::string file;
    bool settings = false;
    *why = grantRefusal(offer.artifact, product,
                        &settings); // once more: the trust file may have changed since the offer was made

    if (why->empty() && offer.back)
    {
        return goBack(product, offer, false, why);
    }

    if (why->empty())
    {
        *why = fetch(product, offer, &file);
    }

    if (!why->empty())
    {
        // nothing ran, so nothing is recorded: the next check may try again
        m_offers[product.name] =
        {
            Offer::Kind::Refused,
            offer.version,
            *why,
            {},
            {},
            settings
        };

        return false;
    }

    return execute(product, offer, file, why);
}

std::string Engine::health(const Product& product) const
{
    if (product.healthCheck.empty())
    {
        return {};
    }

    m_host.working("Checking " + product.name);

    RunRequest request;
    request.file = product.healthCheck[0];
    request.folder = m_host.paths().join(m_folder, "work");

    request.args.assign(product.healthCheck.begin() + 1, product.healthCheck.end());
    request.timeoutSeconds = product.healthCheckSeconds;

    const RunResult result = m_host.runInstalled(request);

    if (result.end == RunResult::End::Exited && result.exitCode == 0)
    {
        return {};
    }

    if (result.end == RunResult::End::Exited)
    {
        return "code " + std::to_string(result.exitCode);
    }

    return result.end == RunResult::End::TimedOut
               ? "not finished after " + std::to_string(request.timeoutSeconds) + " s"
           : result.error.empty() ? "no answer"
                                  : result.error;
}

RunResult Engine::runInstaller(const Product& product, const Offer& offer, const std::string& file)
{
    const InstallerSpec& spec = *offer.artifact.installer;

    say("Checking", product, offer);

    RunResult result;

    if (!Files::matches(m_host, file, offer.artifact.size, offer.artifact.sha256)) // once more, right before it runs
    {
        result.error = "The file changed on this computer before it could run";
    }
    else if (result.error = spec.signer ? m_host.signerProblem(file, *spec.signer) : std::string();
             result.error.empty())
    {
        say("Installing", product, offer);
        result = m_host.run(
        {
            file,
            m_host.paths().join(m_folder, "work"),
            spec.type,
            Arguments::of(spec, file),
            spec.timeoutMinutes * 60,
            offer.artifact.size,
            spec.attended,
            m_config.applications,
            {},
            spec.signer
        });
    }

    return result;
}

bool Engine::execute(const Product& product, const Offer& offer, const std::string& file, std::string* why)
{
    if (!offer.artifact.external())
    {
        return setUp(product, offer, file, why);
    }

    const InstallerSpec& spec = *offer.artifact.installer;

    if (!remember(product, Attempt::Result::Started, *offer.version, {}, why))
    {
        return false; // no record, no run
    }

    const RunResult result = runInstaller(product, offer, file);
    bool restart = offer.artifact.requiresReboot;
    const Attempt end = judge(spec, result, &restart);

    if (result.end == RunResult::End::Exited || result.end == RunResult::End::NotStarted)
    {
        m_host.remove(file); // else it may still be in use
    }

    if (end.result == Attempt::Result::Installed)
    {
        m_state.products[product.name].installer = spec.toJson().dump();
    }

    if (end.result == Attempt::Result::Installed && restart)
    {
        m_state.products[product.name].restartAsked = m_host.now();
    }

    if (end.result == Attempt::Result::Installed && !restart) // after a restart it could only be wrong now
    {
        if (const std::string ill = health(product); !ill.empty())
        {
            return unhealthy(product, offer, ill, why);
        }
    }

    std::string unsaved;
    const bool saved = remember(product, end.result, *offer.version, end.message, &unsaved);

    if (end.result == Attempt::Result::Installed)
    {
        m_offers[product.name] =
        {
            Offer::Kind::Current,
            {},
            {},
            {}
        };
    }

    *why = saved ? end.message : unsaved;

    return saved && end.result != Attempt::Result::Failed;
}

bool Engine::setUp(const Product& product, const Offer& offer, const std::string& file, std::string* why)
{
    if (product.self && !m_takesOver && m_host.cameByMsi())
    {
        return handToCopy(product, offer, file, why);
    }

    if (product.self && !m_takesOver && !m_host.replacesRunning())
    {
        return handOver(product, offer, file, why);
    }

    const auto before = m_state.products[product.name].installed;
    const int way = before ? Version::compare(*offer.version, *before) : 0;

    if (!remember(product, Attempt::Result::Started, *offer.version, {}, why))
    {
        return false; // no record, no run
    }

    say("Checking", product, offer);

    Setup setup(m_host, m_folder);
    bool restart = offer.artifact.requiresReboot;
    std::string failed;
    std::string unsaved;

    if (!Files::matches(m_host, file, offer.artifact.size, offer.artifact.sha256))
    {
        failed = "The file changed on this computer before it could be opened";
    }
    else
    {
        say("Installing", product, offer);
        failed =
            setup.install(file,
                          {
                              product.name, offer.version->toString(), before ? before->toString() : "",
                              !before   ? "install"
                              : way > 0 ? "upgrade"
                              : way < 0 ? "downgrade"
                                        : "repair",
                              m_config.applications, 3600, product.self ? m_folder : std::string(), offer.artifact.size
                          },
                          &restart);
    }

    m_host.remove(file);

    if (failed.empty() && product.self)
    {
        if (failed = proof(own(m_folder), *offer.version); !failed.empty())
        {
            setup.putBack();
        }
    }

    if (const std::string ill = failed.empty() && !restart ? health(product) : std::string(); !ill.empty())
    {
        const std::string left = setup.putBack();

        failed = "Health check failed (" + ill + ")" +
                 (!left.empty() ? ". " + left
                  : before      ? ", back to " + before->toString()
                                : ", and removed again");
    }

    if (failed.empty())
    {
        if (failed = setup.keep(); !failed.empty())
        {
            setup.putBack();
        }
    }

    return finished(product, offer, restart, failed, why);
}

bool Engine::finished(const Product& product, const Offer& offer, bool restart, const std::string& failed,
                      std::string* why)
{
    std::string unsaved;
    if (!failed.empty())
    {
        *why = remember(product, Attempt::Result::Failed, *offer.version, failed, &unsaved) ? failed : unsaved;

        return false;
    }

    if (restart)
    {
        m_state.products[product.name].restartAsked = m_host.now();
    }

    m_state.products[product.name].installer.clear();

    m_offers[product.name] =
    {
        Offer::Kind::Current,
        {},
        {},
        {}
    };

    return remember(product, Attempt::Result::Installed, *offer.version, {}, why);
}

std::string Engine::own(const std::string& folder) const
{
    return m_host.paths().join(folder, m_host.paths().name(m_host.program()));
}

std::string Engine::proof(const std::string& program, const Version& version) const
{
    if (!m_host.tellsHowItEnded(program))
    {
        return {}; // Mac OS 9: it shows when it opens
    }

    RunRequest request;
    request.file = program;
    request.folder = m_host.paths().join(m_folder, "work");
    request.args = { "is-version", version.toString() };
    request.timeoutSeconds = 60;
    const RunResult result = m_host.runInstalled(request);

    if (result.end == RunResult::End::Exited && result.exitCode == 0)
    {
        return {};
    }

    return "The new version does not run on this computer" + (result.error.empty() ? "" : ": " + result.error);
}

bool Engine::startNext(const Product& product, const Offer& offer, const std::vector<std::string>& args,
                       std::string* why)
{
    const std::string next = m_host.paths().join(m_folder, "next");
    RunRequest request;
    request.file = own(next);
    request.folder = next;
    request.args = args;
    request.attended = true; // it waits for this one's end, not the other way round

    if (const RunResult started = m_host.runInstalled(request); started.end == RunResult::End::NotStarted)
    {
        return finished(product, offer, false, started.error, why);
    }

    m_handedOver = true;

    m_offers[product.name] =
    {
        Offer::Kind::Current,
        {},
        {},
        {}
    };

    return true;
}

// Windows 95 lets nobody replace a program that runs. So the new client is put beside this one, shows that it runs, and
// does the rest once this one has ended: Cli's take-over.
bool Engine::handOver(const Product& product, const Offer& offer, const std::string& file, std::string* why)
{
    const std::string next = m_host.paths().join(m_folder, "next");

    if (!remember(product, Attempt::Result::Started, *offer.version, {}, why))
    {
        return false;
    }

    say("Checking", product, offer);

    Setup setup(m_host, m_folder);
    bool restart = false;
    std::string failed;

    if (!Files::matches(m_host, file, offer.artifact.size, offer.artifact.sha256))
    {
        failed = "The file changed on this computer before it could be opened";
    }
    else
    {
        say("Installing", product, offer);
        failed = setup.install(file,
                               {
                                   product.name,
                                   offer.version->toString(),
                                   {},
                                   "install",
                                   m_config.applications,
                                   3600,
                                   next,
                                   offer.artifact.size,
                                   true
                               },
                               &restart);
    }

    if (failed.empty())
    {
        if (failed = proof(own(next), *offer.version); !failed.empty())
        {
            setup.putBack();
        }
    }

    if (failed.empty())
    {
        failed = setup.keep();
    }

    if (!failed.empty())
    {
        m_host.remove(file);
        return finished(product, offer, false, failed, why);
    }

    return startNext(product, offer, { "take-over", product.name }, why);
}

bool Engine::handToCopy(const Product& product, const Offer& offer, const std::string& file, std::string* why)
{
    if (!remember(product, Attempt::Result::Started, *offer.version, {}, why))
    {
        return false;
    }

    say("Checking", product, offer);

    const OwnInstaller installer(m_host, m_folder);
    std::string failed;

    if (!Files::matches(m_host, file, offer.artifact.size, offer.artifact.sha256))
    {
        failed = "The file changed on this computer before it could be opened";
    }

    if (failed.empty())
    {
        failed = installer.copyClient(m_host.paths().join(m_folder, "next"));
    }

    if (!failed.empty())
    {
        m_host.remove(file);
        return finished(product, offer, false, failed, why);
    }

    return startNext(product, offer, { "replace", product.name, offer.version->toString() }, why);
}

bool Engine::replaceBy(const std::string& name, const std::string& version, std::string* why)
{
    if (!known(name, why))
    {
        return false;
    }

    const Product& product = *m_config.product(name);
    const auto wanted = Version::parse(version);

    if (!m_takesOver || !product.self || !wanted || !m_host.cameByMsi())
    {
        *why = "Updraft does this by itself";

        return false;
    }

    const Offer offer = exactly(product, *wanted, *wanted < kVersion ? For::Back : For::Install);
    std::string file;
    std::string failed = offer.kind == Offer::Kind::Ready ? fetch(product, offer, &file) : offer.reason;
    const OwnInstaller installer(m_host, m_folder);

    if (failed.empty())
    {
        failed = installer.keep(file, *wanted);
    }

    if (failed.empty() && !Files::matches(m_host, installer.file(*wanted), offer.artifact.size, offer.artifact.sha256))
    {
        failed = "The file changed on this computer before it could be opened";
    }

    m_host.remove(file);

    bool restart = false;

    if (failed.empty())
    {
        say("Installing", product, offer);
        failed = setUpMsi(*wanted, &restart);
    }

    if (*wanted != kVersion)
    {
        installer.drop(failed.empty() ? kVersion : *wanted);
    }

    return finished(product, { offer.kind, *wanted, {}, {} }, restart, failed, why);
}

std::string Engine::setUpMsi(const Version& version, bool* restart)
{
    using Way = OwnInstaller::Way;
    const OwnInstaller installer(m_host, m_folder);
    std::string failed = installer.run(version, version < kVersion ? Way::Back : Way::Forward, restart);

    if (failed.empty() && *restart)
    {
        return {}; // the files that were in use change then
    }

    if (failed.empty())
    {
        failed = proof(own(m_folder), version);
    }

    if (failed.empty() || proof(own(m_folder), kVersion).empty())
    {
        return failed; // it works, or Windows Installer put everything back itself
    }

    bool later = false;
    const std::string left = installer.run(kVersion, Way::Back, &later);

    return failed + (left.empty() ? ", back to " + kVersion.toString() : ". " + left);
}

bool Engine::takeOver(const std::string& name, std::string* why)
{
    if (!known(name, why))
    {
        return false;
    }

    const Product& product = *m_config.product(name);
    const Offer me = exactly(product, kVersion);

    if (!product.self || me.kind != Offer::Kind::Ready)
    {
        *why = product.self ? me.reason : name + " is not Updraft itself";

        return product.self && finished(product, { me.kind, kVersion, {}, {} }, false, me.reason, why);
    }

    return run(product, me, why);
}

// The new version is there, but does not work: back to the one before, where that is possible.
bool Engine::unhealthy(const Product& product, const Offer& offer, const std::string& ill, std::string* why)
{
    ProductState& state = m_state.products[product.name];

    if (state.installed && *state.installed != *offer.version)
    {
        state.previous = state.installed;
    }

    state.installed = offer.version;
    state.installedAt = m_host.now();

    m_offers[product.name] =
    {
        Offer::Kind::Current,
        {},
        {},
        {}
    };

    const std::string said = "Health check failed (" + ill + ")";
    std::string back;

    if (!remember(product, Attempt::Result::Failed, *offer.version, said, why))
    {
        return false;
    }

    const bool older = state.previous && *state.previous < *offer.version && rollBack(product.name, &back, true);
    *why = said + (older          ? ", back to " + m_state.products[product.name].installed->toString()
                   : back.empty() ? ""
                                  : ". " + back);

    return false;
}

// Only an exit code the manifest lists is a success.
Attempt Engine::judge(const InstallerSpec& spec, const RunResult& r, bool* restart) const
{
    using R = Attempt::Result;

    const auto as = [](R result, std::string message)
    {
        return Attempt
        {
            result,
            {},
            {},
            std::move(message)
        };
    };

    switch (r.end)
    {
    case RunResult::End::NotStarted:
        return as(R::Failed, r.error.empty() ? "Could not be started" : r.error);
    case RunResult::End::TimedOut:
        return as(R::Failed,
                  "Not finished after " + std::to_string(spec.timeoutMinutes) + " min; parts of it may still run");
    case RunResult::End::Unknown:
        return as(R::Opened, "Opened: finish it in its own window");
    case RunResult::End::Exited:
        break;
    }

    if (spec.attended)
    {
        return as(R::Opened, "Opened: finish it in its own window");
    }

    if (Words::has(spec.rebootCodes, r.exitCode))
    {
        *restart = true;

        return as(R::Installed, {});
    }

    if (Words::has(spec.successCodes, r.exitCode))
    {
        return as(R::Installed, {});
    }

    return as(R::Failed, "Ended with code " + std::to_string(r.exitCode));
}

std::vector<ProductStatus> Engine::status() const
{
    std::vector<ProductStatus> out;

    for (const Product& p : m_config.products)
    {
        out.push_back(statusOf(p));
    }

    return out;
}

ProductStatus Engine::statusOf(const Product& product) const
{
    ProductStatus status;
    status.name = product.name;
    const auto known = m_state.products.find(product.name);
    const ProductState state = known == m_state.products.end() ? ProductState{} : known->second;
    const auto found = m_offers.find(product.name);
    const Offer offer = found == m_offers.end() ? Offer{} : found->second;

    if (state.installed)
    {
        status.installed = state.installed->toString();
    }

    if (offer.version)
    {
        status.available = offer.version->toString();
    }

    status.canInstall = offer.kind == Offer::Kind::Ready;

    const bool open = status.canInstall || offer.kind == Offer::Kind::Waiting;

    status.skipped = open && state.skipped == offer.version;
    status.canLater = open && !offer.attended();
    status.canWindow =
        status.canLater && (!product.schedule.empty() || !m_config.schedule.empty() || m_config.window.enabled);
    status.canReinstall = state.installed && offer.kind != Offer::Kind::NotChecked;

    if (status.canReinstall && state.previous && *state.previous < *state.installed)
    {
        status.previous = state.previous->toString();
    }

    status.restart = state.restartAsked.has_value();
    status.notes = offer.notes;
    status.channel = product.channel;
    status.attended = status.canInstall && offer.attended();
    describe(status, product, state, offer);
    return status;
}

// The most pressing thing first.
void Engine::describe(ProductStatus& status, const Product& product, const ProductState& state,
                      const Offer& offer) const
{
    using R = Attempt::Result;
    using K = ProductStatus::Kind;
    const bool same =
        !offer.version ||
        state.last.version == *offer.version; // an older version's trouble is over once a newer one is offered

    if (product.self && m_handedOver)
    {
        return tell(&status, K::Restart, "Restart", "Updraft starts again as " + state.last.version.toString());
    }

    if (same && state.last.result == R::Started)
    {
        return tell(&status, K::Failed, "Interrupted",
                    "Interrupted: " + state.last.version.toString() + " may be half installed", "Install it again.");
    }

    if (status.skipped)
    {
        return tell(&status, K::Skipped, "Skipped", "Skipped until there is a version after " + status.available);
    }

    if (offer.kind == Offer::Kind::Waiting)
    {
        return tell(&status, K::Waiting, "Waiting", offer.reason);
    }

    if (offer.kind == Offer::Kind::Refused)
    {
        return tell(&status, K::Blocked, "Blocked", offer.reason,
                    offer.settings ? "This computer's administrator can change that in the settings."
                                   : "Tell whoever publishes it.");
    }

    if (same && state.last.result == R::Failed)
    {
        return tell(&status, K::Failed, "Failed", "Failed: " + state.last.message,
                    "Try again, or tell whoever publishes it.");
    }

    if (same && state.last.result == R::Opened)
    {
        return tell(&status, K::Waiting, "Opened", state.last.message);
    }

    if (status.restart)
    {
        return tell(&status, K::Restart, "Restart", "Restart to finish", "Restart this computer.");
    }

    describeOffer(status, product, state, offer);
}

// Nothing went wrong and nobody has to do anything first.
void Engine::describeOffer(ProductStatus& status, const Product& product, const ProductState& state,
                           const Offer& offer) const
{
    using K = ProductStatus::Kind;

    if (offer.kind == Offer::Kind::Ready)
    {
        const auto currentGate = gate(product, offer);
        const bool byItself = !status.attended && !m_state.paused && !currentGate.reason.empty() && currentGate.until;
        const std::string manual = offer.back ? "The publisher goes back to " + status.available : "Ready to install";

        return tell(&status, K::Ready, byItself && currentGate.reason != "approval" ? "Scheduled" : "Ready",
                    byItself ? "Installs by itself after " + when(*currentGate.until) : manual);
    }

    if (product.self && state.installed && *state.installed != kVersion)
    {
        status.renewed = true;

        return tell(&status, K::Restart, "Restart", "Open Updraft again to finish", "Quit Updraft and open it again.");
    }

    if (offer.kind == Offer::Kind::Current && state.installed)
    {
        return tell(&status, K::Current, "Up to date", "Up to date");
    }

    if (offer.kind == Offer::Kind::Current)
    {
        return tell(&status, K::Unknown, "No update", "Nothing to install: " + offer.reason);
    }

    tell(&status, K::Unknown, "Not checked", "Not checked");
}

void Engine::tell(ProductStatus* status, ProductStatus::Kind kind, std::string state, std::string message,
                  std::string advice)
{
    status->kind = kind;
    status->state = std::move(state);
    status->message = std::move(message);
    status->advice = std::move(advice);
}

std::string Engine::headline(const std::vector<ProductStatus>& all)
{
    using K = ProductStatus::Kind;

    const auto count = [&all](auto what)
    {
        return int(std::count_if(all.begin(), all.end(), what));
    };

    const auto command = [](const ProductStatus& s)
    {
        return s.canInstall && s.kind == K::Ready;
    };

    const int ready = count(command);

    const auto isInTrouble = [](const ProductStatus& s)
    {
        return s.kind == K::Failed || s.kind == K::Blocked;
    };

    const int trouble = count(isInTrouble);
    std::string out;

    if (ready > 0)
    {
        out = std::to_string(ready) + (ready == 1 ? " update ready" : " updates ready");
    }

    if (trouble > 0)
    {
        out += (out.empty() ? "" : ", ") + std::to_string(trouble) +
               (trouble == 1 ? " needs attention" : " need attention");
    }

    if (!out.empty())
    {
        return out;
    }

    const auto needsRestart = [](const ProductStatus& s)
    {
        return s.kind == K::Restart;
    };

    if (count(needsRestart))
    {
        return "Restart to finish";
    }

    const auto isWaiting = [](const ProductStatus& s)
    {
        return s.kind == K::Waiting;
    };

    if (count(isWaiting))
    {
        return "Waiting";
    }

    const auto isUnchecked = [](const ProductStatus& s)
    {
        return s.state == "Not checked";
    };

    return count(isUnchecked) ? "Not checked yet" : "Everything is up to date";
}

} // namespace updraft::legacy
