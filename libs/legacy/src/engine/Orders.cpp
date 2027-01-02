#include "Orders.h"

#include "Offer.h"
#include "updraft/base/Json.h"
#include "updraft/legacy/Desk.h"
#include "updraft/legacy/FilesDesk.h"
#include "updraft/legacy/Product.h"
#include "updraft/legacy/Release.h"
#include "updraft/model/Grant.h"

#include <optional>
#include <utility>

namespace updraft::legacy
{

Orders::Orders(Common& common, Installs& installs, ChosenSoftware& chosenSoftware, Choices& choices,
               PolicyCheck& policyCheck, Restarts& restarts)
    : m_common(common),
      m_installs(installs),
      m_chosenSoftware(chosenSoftware),
      m_choices(choices),
      m_policyCheck(policyCheck),
      m_restarts(restarts)
{}

void Orders::obey()
{
    if (!m_common.commands)
    {
        return;
    }

    std::string why;
    if (m_common.commands->waiting())
    {
        const auto checkNow = [this, &why]
        {
            return m_policyCheck.check(&why);
        };

        const auto setPaused = [this, &why](bool paused)
        {
            return m_choices.pause(paused, &why);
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
            return m_chosenSoftware.orderedAway(c);
        };

        const auto openDesk = [this](const fleet::Command& c, const fleet::ApprovedBy& by, std::string* said)
        {
            return orderedDesk(c, by, said);
        };

        const auto openFiles = [this](const fleet::Command& c, const fleet::ApprovedBy& by, std::string* said)
        {
            return orderedFiles(c, by, said);
        };

        const auto doFiles = [this](const fleet::Command& c, const fleet::ApprovedBy& by)
        {
            return m_common.files->job(c, by);
        };

        const auto steer = [this](const fleet::JobControl& job)
        {
            const auto outcome = m_restarts.control(job);

            return outcome || !m_common.files ? outcome : m_common.files->control(job);
        };

        const auto planRestart = [this](const fleet::Command& c, const fleet::ApprovedBy& by)
        {
            return m_restarts.order(c, by);
        };

        m_common.commands->run(
        {
            checkNow, setPaused, installOrderedNow, goBackOrdered, removeOrdered, openDesk, openFiles, doFiles, steer,
            planRestart
        });
    }

    if (m_common.files)
    {
        m_common.files->work();
    }

    m_common.commands->runTasks();
    m_common.commands->tellPeople();
    m_restarts.look(); // last: it may be the end of this run
}

Desk::Way Orders::wayToRelay()
{
    return
    {
        [this](const std::string& session, const base::Json& body, int* status, base::Json* answer)
        {
            return m_common.membership->relay(session, body, status, answer);
        },
        [this](const std::string& session, const std::string& link, const std::string& ticket)
        {
            return m_common.membership->line(session, link, ticket);
        }
    };
}

Commands::Outcome Orders::orderedFiles(const fleet::Command& c, const fleet::ApprovedBy& by, std::string* said)
{
    Desk::End end = FilesDesk(m_common.host, m_common.config.files, m_common.state, m_common.scopeId(), *m_common.files,
                              m_common.membership->signing())
                        .run(c, by, m_common.membership->ticket(c.files.session), wayToRelay());
    *said = std::move(end.detail);

    return { end.outcome, end.code };
}

Commands::Outcome Orders::orderedDesk(const fleet::Command& c, const fleet::ApprovedBy& by, std::string* said)
{
    Desk::End end =
        Desk(m_common.host, m_common.config.desktop, m_common.state, m_common.scopeId(), m_common.membership->signing())
            .run(c, by, m_common.membership->ticket(c.desktop.session), wayToRelay());
    *said = std::move(end.detail);

    return { end.outcome, end.code };
}

// As a person here would, but for what the command says itself: the licence, and whether it may come at any time.
Commands::Outcome Orders::ordered(const fleet::Command& c)
{
    using Outcome = Commands::Outcome;
    std::string why;
    const bool chosen = !m_chosenSoftware.managed(c.product);

    if (chosen && !m_common.catalogue->grant(c.product) && !m_policyCheck.check(&why))
    {
        return { "failed", "check" }; // it may just have been published
    }

    if (chosen && !m_common.catalogue->find(c.product))
    {
        return { "refused", "no-product" };
    }

    const auto grant = chosen ? m_common.catalogue->grant(c.product) : std::nullopt;

    if (chosen && !grant)
    {
        return { "refused", "not-granted" };
    }

    if (chosen && grant->kind != Grant::Kind::Release)
    {
        return { "refused", "system-package" };
    }

    if (!c.overrideWindow && m_chosenSoftware.held())
    {
        return { "refused", "held" };
    }

    if (!c.acceptLicense.empty())
    {
        m_common.accepted[c.product] = c.acceptLicense;
        m_common.offers.clear();
    }

    if (chosen && !m_chosenSoftware.choose(c.product, true, &why))
    {
        return { "failed", "state" };
    }

    const Outcome end = installOrdered(c);

    m_chosenSoftware.dropFailedChoices();
    return end;
}

Commands::Outcome Orders::installOrdered(const fleet::Command& c)
{
    using Outcome = Commands::Outcome;
    std::string why;

    if ((m_common.offers.empty() || !m_common.offers.count(c.product)) && !m_policyCheck.check(&why))
    {
        return { "failed", "check" };
    }

    const Product* product = m_common.config.product(c.product);
    const Offer offer = m_common.offers[c.product];

    if (offer.kind == Offer::Kind::Current)
    {
        const auto& installed = m_common.state.products[c.product].installed;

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

    if (!m_installs.run(*product, offer, &why))
    {
        return { "failed", "install" };
    }

    return m_common.handedOver ? Outcome{ "", offer.version->toString() }
                               : Outcome{ "applied", "" }; // the new client says whether it is there
}

Commands::Outcome Orders::orderedBack(const fleet::Command& c)
{
    std::string why;

    if (!m_common.config.product(c.product))
    {
        return { "refused", "no-product" };
    }

    if (m_common.offers.empty() && !m_policyCheck.check(&why))
    {
        return { "failed", "check" };
    }

    const auto& previous = m_common.state.products[c.product].previous;
    if (!c.version.empty() && (!previous || previous->toString() != c.version))
    {
        return { "failed", "rollback" };
    }

    return m_installs.rollBack(c.product, &why) ? Commands::Outcome{ "applied", "" }
                                                : Commands::Outcome{ "failed", "rollback" };
}

} // namespace updraft::legacy
