#include "updraft/agent/SettingsEndpoint.h"

#include "updraft/agent_config/AgentConfig.h"

#include "updraft/agent/CentralSettings.h"
#include "updraft/agent/DeskEndpoint.h"
#include "updraft/agent/OwnFile.h"
#include "updraft/agent/SettingValues.h"
#include "updraft/agent_sessions/ConsoleUser.h"
#include "updraft/base/Crypto.h"
#include "updraft/base/Fs.h"
#include "updraft/base/Process.h"
#include "updraft/ipc/Client.h"
#include "updraft/model/SettingsKeeper.h"
#include "updraft/settings/SettingRow.h"
#include "updraft/settings/SettingRows.h"

namespace updraft::agent
{

using base::Fs;
using base::Json;
using ipc::Reply;

SettingsEndpoint::SettingsEndpoint(io::Reactor& reactor, const AgentConfig& config, Ask ask)
    : m_config(config),
      m_server(reactor,
               [this, ask = std::move(ask)](const std::string& m, const Json& p)
               {
                   return handle(m_config, ask(), m, p);
               })
{
    const auto who = [this](const ipc::Peer& peer)
    {
        return DeskEndpoint::authorize(m_config.scope, peer, &ConsoleUser::is).empty()
                   ? std::string()
                   : std::string("refused: only the user at this machine's screen");
    };

    m_server.setAdmission(who, 4, 16);

    auto authorizer = [who](const std::string&, const ipc::Peer& peer)
    {
        return who(peer);
    };

    m_server.setAuthorizer(std::move(authorizer));
}

bool SettingsEndpoint::listen(const std::string& agentName, std::string* err)
{
    m_server.setOpenToUsers(m_config.scope == Scope::System);
    return m_server.listen(ipc::Client::settingsName(agentName), m_config.scope == Scope::System, err);
}

void SettingsEndpoint::announce()
{
    m_server.broadcast("settingsChanged", Json(Json::Object{}));
}

// The file as it is now, not as it was when the agent started: a second change is made on top of the first.
Json SettingsEndpoint::view(const AgentConfig& c, const Now& now)
{
    const Json own =
        Json::parse(Fs::readFile(c.file, CentralSettings::kMaxOwn).value_or("")).value_or(Json(Json::Object{}));
    const auto fleet =
        SettingsKeeper::parse(Fs::readFile(c.stateDir + CentralSettings::kFile, CentralSettings::kMaxOwn).value_or(""));

    const auto charset = [&c](const std::string& path)
    {
        return SettingValues::at(c, path);
    };

    auto rows = settings::SettingRows::of(own, fleet, SettingValues::paths(own), charset);

    for (settings::SettingRow& r : rows.rows)
    {
        r.system = SystemReport::below(now.system, r.path);
    }

    return Json()
        .set("settings", rows.toJson())
        .set("scope", c.scope == Scope::User ? "user" : "system")
        .set("config", c.file)
        .set("program", base::Process::executablePath())
        .set("waiting", now.waiting)
        .set("undone", c.undone)
        .set("root", base::Crypto::sha256Hex(c.rootCertificate))
        .set("fleet", !c.report.url.empty());
}

Reply SettingsEndpoint::handle(const AgentConfig& c, const Now& now, const std::string& method, const Json& params)
{
    if (c.file.empty())
    {
        return Reply::fail("this agent has no settings file");
    }

    if (method == "settings")
    {
        return Reply::ok(view(c, now));
    }

    if (method != "settingsCheck")
    {
        return Reply::fail("unknown method '" + method + "'");
    }

    std::string why;

    const auto edit = settings::SettingsEdit::parse(params["edit"].dump(), &why);
    if (edit)
    {
        why = OwnFile::check(c.file, *edit);
    }

    return Reply::ok(Json().set("problem", why));
}

} // namespace updraft::agent
