#include "ClientEngine.h"

#include "updraft/base/Result.h"
#include "updraft/base/Time.h"
#include "updraft/legacy/Attempt.h"
#include "updraft/legacy/Catalogue.h"
#include "updraft/legacy/Commands.h"
#include "updraft/legacy/Membership.h"
#include "updraft/legacy/Product.h"
#include "updraft/legacy/Setup.h"
#include "updraft/legacy/State.h"
#include "updraft/model/Trust.h"

#include <chrono>
#include <memory>
#include <utility>
#include <vector>

namespace updraft::legacy
{

ClientEngine::ClientEngine(Host& host, Config config, std::string folder)
    : m_common(host, std::move(config), std::move(folder)),
      m_record(m_common),
      m_ownChange(OwnChange::of(m_common, m_record)),
      m_offerFinder(m_common, *m_ownChange),
      m_fetcher(m_common, m_offerFinder),
      m_installs(m_common, m_record, m_offerFinder, m_fetcher, *m_ownChange),
      m_softwareRemoval(m_common, m_offerFinder, m_installs),
      m_chosenSoftware(m_common, m_offerFinder, m_installs, m_softwareRemoval),
      m_choices(m_common, m_offerFinder),
      m_statusWords(m_common, m_offerFinder),
      m_ownComputer(m_common),
      m_helpDesk(m_common),
      m_aboutPage(m_common, m_ownComputer, m_helpDesk),
      m_reports(m_common, m_offerFinder, m_chosenSoftware, m_ownComputer),
      m_ownProduct(m_common, m_record, *m_ownChange),
      m_policyCheck(m_common, m_offerFinder, m_ownProduct),
      m_systemCare(m_common),
      m_restarts(m_common),
      m_orders(m_common, m_installs, m_chosenSoftware, m_choices, m_policyCheck, m_restarts)
{}

std::vector<std::string> ClientEngine::services() const
{
    return m_common.host.restartsServices() ? m_common.config.selfService.services : std::vector<std::string>();
}

std::optional<base::TimePoint> ClientEngine::advisedAt() const
{
    return m_common.config.selfService.health ? m_common.state.advice.at : std::nullopt;
}

std::vector<std::pair<std::string, std::string>> ClientEngine::facts() const
{
    auto all = m_aboutPage.facts();

    if (const std::string planned = m_restarts.words(); !planned.empty())
    {
        all.insert(all.begin(), { "Restart planned", planned });
    }

    return all;
}

std::string ClientEngine::clock() const
{
    return Common::when(m_common.host.now());
}

bool ClientEngine::open(std::string* why)
{
    if (!m_common.host.makeFolder(m_common.folder))
    {
        *why = "Cannot create " + m_common.folder;

        return false;
    }

    auto state = m_common.file.load(why);

    if (!state)
    {
        return false;
    }

    m_common.state = std::move(*state);
    m_common.trust = Trust(m_common.config.rootKey);
    m_common.trust.restore(m_common.state.trust);

    const base::TimePoint started = m_common.host.now() - std::chrono::seconds(m_common.host.uptimeSeconds());
    for (auto& [name, p] : m_common.state.products)
    {
        if (p.restartAsked && started > *p.restartAsked)
        {
            p.restartAsked.reset();
        }
    }

    for (Product& p : m_common.config.products)
    {
        if (const auto it = m_common.state.products.find(p.name);
            it != m_common.state.products.end() && !it->second.channel.empty())
        {
            p.channel = it->second.channel;
        }
    }

    m_common.host.useProxy(m_common.config.proxy);

    if (!m_common.nameMachine(why))
    {
        return false;
    }

    const auto saveState = [this](std::string* w)
    {
        return m_common.file.save(m_common.state, w);
    };

    m_common.catalogue = std::make_unique<Catalogue>(m_common.host, m_common.config, m_common.state, m_common.trust,
                                                     m_common.scopeId(), m_common.folder, saveState);
    m_common.catalogue->load();

    m_ownProduct.refresh();

    for (const auto& [id, choice] : State::Chosen(m_common.state.chosen))
    {
        m_chosenSoftware.enlist(id);
    }

    if (m_common.hasFleet())
    {
        joinFleet();
    }

    settle(); // what it finds is for the fleet, too

    if (!m_common.takesOver)
    {
        m_chosenSoftware.dropFailedChoices();
    }

    if (m_common.commands && !m_common.takesOver)
    {
        m_common.commands->interrupted(Common::version().toString());
        m_restarts.open();
    }

    return true;
}

void ClientEngine::joinFleet()
{
    const auto save = [this](std::string* w)
    {
        return m_common.file.save(m_common.state, w);
    };

    m_common.membership = std::make_unique<Membership>(m_common.host, m_common.config, m_common.state, m_common.trust,
                                                       m_common.scopeId(), save);
    m_common.membership->goWhereItWas();
    m_common.commands = std::make_unique<Commands>(m_common.host, m_common.config, m_common.state, m_common.trust,
                                                   m_common.scopeId(), m_common.folder, save);
    openFiles();
}

// Only where commands are taken: nobody else asks for anything there.
void ClientEngine::openFiles()
{
    DiskCalls* disks = m_common.host.disks();

    if (!disks || !m_common.config.files.enabled || !m_common.config.report.commands || m_common.takesOver)
    {
        return;
    }

    const auto post = [this](const std::string& what, const base::Json& body, int* status, base::Json* answer)
    {
        return m_common.membership->files(what, body, status, answer);
    };

    const auto say = [this](const base::Json& report)
    {
        m_common.membership->tellNow(report);
    };

    const auto tell = [this](const std::string& command, const Commands::Outcome& how)
    {
        m_common.commands->tell(command, how);
    };

    const auto save = [this]
    {
        std::string why;

        return m_common.file.save(m_common.state, &why);
    };

    m_common.files =
        std::make_unique<FileOrders>(FileOrders::Around
        {
            m_common.host,
            m_common.config,
            m_common.state,
            m_common.trust,
            m_common.scopeId(),
            post,
            say,
            tell,
            save
        },
                                     *disks, m_common.folder);
}

bool ClientEngine::talk(bool takeCommands)
{
    m_systemCare.keepSystem();

    if (!m_common.membership)
    {
        return false;
    }

    m_common.host.working("Asking the fleet server");

    const std::string trust = m_policyCheck.followTrust(); // it says which server is the fleet's
    bool news = false;

    m_common.fleetTrouble = m_common.membership->talk(m_reports.about(), *m_common.commands, takeCommands, &news);

    if (m_common.membership->reached())
    {
        m_systemCare.systemTold();
    }

    if (!m_common.fleetTrouble.empty() && !trust.empty())
    {
        m_common.fleetTrouble += " (" + trust + ")";
    }

    if (!m_common.config.enrollCode.empty() && m_common.state.member.joined())
    {
        Membership::dropCode(m_common.host, m_common.folder); // others could read it; used twice it does no harm
    }

    return news;
}

Waiting ClientEngine::hear()
{
    return m_common.membership ? m_common.membership->hear(*m_common.commands, editions()) : Waiting();
}

base::Json ClientEngine::editions() const
{
    return m_common.fleetPublishes() ? base::Json()
                                           .set("policy", m_common.state.policies.lastSerial())
                                           .set("catalog", m_common.state.catalogues.lastSerial())
                                     : base::Json();
}

// The computer stopped while a package was being installed: it is as it was before, and a person decides what is next.
void ClientEngine::settle()
{
    std::string trouble;
    std::string why;
    const bool cutOff = Setup(m_common.host, m_common.folder).recover(&trouble);
    std::vector<Product> leaving; // what the settings no longer name can be among them

    for (const auto& [name, p] : m_common.state.products)
    {
        if (p.removing)
        {
            leaving.push_back({});
            leaving.back().name = name;
        }
    }

    for (const Product& p : leaving)
    {
        m_softwareRemoval.settleRemoval(p, trouble);
    }

    for (const Product& p : m_common.config.products)
    {
        if (p.self && !m_common.takesOver && !cutOff)
        {
            m_record.settleSelf(p);
        }
    }

    for (const Product& p : m_common.config.products)
    {
        if (!cutOff)
        {
            return;
        }

        const Attempt last = m_common.state.products[p.name].last;
        if (last.result == Attempt::Result::Started)
        {
            m_record.remember(p, Attempt::Result::Failed, last.version,
                              trouble.empty() ? "Interrupted and rolled back" : "Interrupted. " + trouble, &why);
        }
    }
}

void ClientEngine::installAutomatic()
{
    m_chosenSoftware.followAssigned();

    std::vector<const Product*> all;

    for (const Product& p : m_common.config.products)
    {
        if (m_offerFinder.due(p))
        {
            all.push_back(&p);
        }
    }

    m_common.automatic = true;
    m_installs.installThese(all);
    m_common.automatic = false;
}

} // namespace updraft::legacy
