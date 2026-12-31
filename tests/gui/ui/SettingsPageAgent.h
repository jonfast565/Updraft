// +--------------------------------------------------------------------------------------------------+
// | File:        SettingsPageAgent.h                                                                 |
// | Description: One agent's settings socket with a real file behind it; its window's changes go     |
// |              through what updraftd does with them.                                               |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/agent/CentralSettings.h"
#include "updraft/agent/SettingsEndpoint.h"
#include "updraft/agent_config/AgentConfig.h"
#include "updraft/base/Fs.h"
#include "updraft/io/QtReactor.h"
#include "updraft/ipc/Server.h"
#include "updraft/model/SettingsKeeper.h"

#include <doctest/doctest.h>

#include <QTemporaryDir>
#include <QTest>

#include <cmath>
#include <cstring>

using namespace updraft;

// One agent's settings socket with a real file behind it; its window's changes go through what updraftd does with them.
class SettingsPageAgent
{
public:
    static base::Json json(const std::string& text)
    {
        std::string why;
        const auto parsed = base::Json::parse(text, &why);

        REQUIRE_MESSAGE(parsed, why);
        return *parsed;
    }

public:
    SettingsPageAgent(const std::string& name, const std::string& scope, const std::string& more = "");

    std::string file() const { return (m_dir.path() + "/agent.json").toStdString(); }

    base::Json own() const { return json(base::Fs::readFile(file(), 1 << 20).value_or("")); }

    void fleet(const std::string& settings)
    {
        SettingsKeeper keeper;

        keeper.offer({ SettingsSchema::Part::Everyday, 1, "m", {}, json(settings) });
        REQUIRE(base::Fs::writeFileAtomic(m_dir.path().toStdString() + agent::CentralSettings::kFile, keeper.dump()));
        load();
    }

    void load();

    void system(SystemReport::States states)
    {
        m_now.system = std::move(states);
        m_server.broadcast("settingsChanged", base::Json(base::Json::Object{}));
    }

    void undo(const std::string& why)
    {
        m_config.undone = why;
        m_server.broadcast("settingsChanged", base::Json(base::Json::Object{}));
    }

private:
    QTemporaryDir m_dir;
    io::QtReactor m_reactor;
    agent::AgentConfig m_config;
    agent::SettingsEndpoint::Now m_now;
    ipc::Server m_server;
};
