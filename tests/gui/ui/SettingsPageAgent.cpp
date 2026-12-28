#include "SettingsPageAgent.h"

#include "support/RootText.h"
#include "updraft/agent/CentralSettings.h"
#include "updraft/agent/SettingsEndpoint.h"
#include "updraft/base/Fs.h"
#include "updraft/ipc/Client.h"
#include "updraft/settings/LocalSettings.h"
#include "updraft/settings_ui/SettingName.h"
#include "updraft/ui/TrayController.h"

#include <doctest/doctest.h>

#include <QTest>

#include <cmath>
#include <cstring>

using namespace updraft;

SettingsPageAgent::SettingsPageAgent(const std::string& name, const std::string& scope, const std::string& more)
    : m_server(m_reactor,
               [this](const std::string& m, const base::Json& p)
               {
                   return agent::SettingsEndpoint::handle(m_config, m_now, m, p);
               })
{
    REQUIRE(m_dir.isValid());

    const std::string dir = m_dir.path().toStdString();

    REQUIRE(
        base::Fs::writeFileAtomic(file(),
                                  json(R"({"root_certificate":")" UPDRAFT_TEST_ROOT
                                       R"(","source":{"kind":"https","url":"https://u.example.org/"},"products":[])" +
                                       more + "}")
                                      .set("scope", scope)
                                      .set("state_dir", dir)
                                      .set("ipc_name", dir + "/none")
                                      .dump(2),
                                  base::Fs::Access::Private));
    load();

    std::string why;

    REQUIRE_MESSAGE(m_server.listen(ipc::Client::settingsName(name), false, &why), why);
}

void SettingsPageAgent::load()
{
    std::string why;
    const auto log = [](const std::string&, const std::string&) {};
    auto settings = agent::CentralSettings::load(file(), &why, log, false);

    REQUIRE_MESSAGE(settings, why);
    m_config = *settings;
    m_server.broadcast("settingsChanged", base::Json(base::Json::Object{}));
}
