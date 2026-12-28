#include "EmbeddedAgent.h"

#include "updraft/agent/CentralSettings.h"
#include "updraft/agent/OwnFile.h"
#include "updraft/io/Metered.h"

#include <QDebug>

using namespace updraft;
using agent::CentralSettings;

bool EmbeddedAgent::begin(bool ownFile, const std::string& undone, std::string* why)
{
    const CentralSettings::Log log = [](const std::string&, const std::string& m)
    {
        qWarning("agent: %s", m.c_str());
    };

    auto cfg = ownFile ? CentralSettings::again(m_file, why, log) : CentralSettings::load(m_file, why, log);

    if (!cfg)
    {
        return false;
    }

    cfg->scope = base::AppPaths::Scope::User; // an in-process agent never runs machine-wide
    cfg->undone = undone;
    m_network = std::make_unique<io::QtNetwork>();

    if (const auto px = agent::AgentService::proxyFor(*cfg))
    {
        m_network->setProxy(*px);
    }

    m_service = std::make_unique<agent::AgentService>(
        *cfg, agent::ServiceIo
        {
            m_reactor,
            m_network->http(),
            &io::Metered::now
        });

    if (!m_service->start(why))
    {
        m_service.reset();
        return false;
    }

    m_name = cfg->ipcName;
    m_good = cfg->own;

    const auto onEngineEvent = [this](const std::string& name, const base::Json& params)
    {
        if (name != "reloadPending")
        {
            return;
        }

        auto path = [this, own = params["own"].asBool()]
        {
            again(own);
        };

        m_reactor.post(std::move(path));
    };

    m_service->engine().addEventListener(onEngineEvent);
    return true;
}

// As updraftd does it: a change made here that it can't start with is taken back.
void EmbeddedAgent::again(bool ownFile)
{
    std::string why;

    m_service.reset();

    if (begin(ownFile, {}, &why))
    {
        return;
    }

    std::string ignored;
    if (ownFile && agent::OwnFile::write(m_file, m_good).empty() && begin(true, why, &ignored))
    {
        return;
    }

    qWarning("agent: %s", why.c_str());
}
