#include "NetbootReader.h"

#include "updraft/agent_config/WindowsSource.h"
#include "updraft/certs/Certificate.h"
#include "updraft/fleet/Fetch.h"

#include <algorithm>
#include <cctype>
#include <map>
#include <set>

namespace updraft::agent
{

bool NetbootReader::read()
{
    using Step = bool (NetbootReader::*)();

    static const Step steps[] =
    {
        &NetbootReader::network, &NetbootReader::services, &NetbootReader::agent, &NetbootReader::windows
    };

    const auto matches = [this](auto step)
    {
        return (this->*step)();
    };

    return std::all_of(std::begin(steps), std::end(steps), matches);
}

bool NetbootReader::network()
{
    m_c->helper = str(m_o["dhcp"]) == "helper";

    if (m_c->helper)
    {
        return nothingOfTheHelpers();
    }

    const std::string mode = str(m_o["dhcp"], "dnsmasq");
    if (mode != "dnsmasq" && mode != "proxy" && mode != "none")
    {
        return refuse(m_why, "netboot.dhcp must be dnsmasq, proxy, none or helper");
    }

    return boot_net::BootNetwork::read(m_o, "netboot.", m_c, m_why);
}

bool NetbootReader::nothingOfTheHelpers()
{
    std::vector<std::string> keys = boot_net::BootNetwork::keys();

    keys.insert(keys.end(), { "dnsmasq", "work_dir" });

    for (const std::string& key : keys)
    {
        if (key != "dhcp" && m_o.contains(key))
        {
            return refuse(m_why, "netboot." + key +
                                     " is the boot helper's to know (sudo updraft-boot-helper install): leave it out");
        }
    }

    return true;
}

bool NetbootReader::agent()
{
    const base::Json& agentConfig = m_o["agent_config"];

    if (agentConfig.isNull())
    {
        return true;
    }

    if (!agentConfig.isObject() ||
        !certs::Certificate::parseRootText(agentConfig["root_certificate"].asString(), nullptr))
    {
        return refuse(m_why, "netboot.agent_config must be an agent config object with its root_certificate");
    }

    m_c->agentConfig = agentConfig;
    return true;
}

bool NetbootReader::windows()
{
    const base::Json& windows = m_o["windows"];

    if (windows.isNull())
    {
        return true;
    }

    WindowsSource& source = m_c->windows;

    if (!windows.isObject() || !file(windows["wimboot_arm64"], &source.wimbootArm64) ||
        !file(windows["wimboot_amd64"], &source.wimbootAmd64))
    {
        return refuse(
            m_why,
            "netboot.windows.wimboot_arm64 and .wimboot_amd64 must be {name, sha256} of files in the downloads folder");
    }

    if (source.wimbootArm64.empty() && source.wimbootAmd64.empty())
    {
        return refuse(m_why, "netboot.windows must pin wimboot_arm64 and/or wimboot_amd64");
    }

    source.share = str(windows["share"]);
    source.shareUser = str(windows["share_user"]);
    source.sharePassword = str(windows["share_password"]);
    source.sharePort = windows["share_port"].isNumber() ? int(windows["share_port"].integer().value_or(-1)) : 0;

    if (!WindowsSource::validShare(source.share))
    {
        return refuse(m_why, "netboot.windows.share must be \\\\host\\name");
    }

    if (source.sharePort < 0 || source.sharePort > 65535)
    {
        return refuse(m_why, "netboot.windows.share_port must be a port number");
    }

    if (source.shareUser.empty() || source.sharePassword.empty() || !WindowsSource::cmdSafe(source.shareUser) ||
        !WindowsSource::cmdSafe(source.sharePassword))
    {
        return refuse(
            m_why,
            "netboot.windows.share_user and .share_password must be set, without spaces, quotes or any of % ^ & | < > !");
    }

    return true;
}

bool NetbootReader::file(const base::Json& f, fleet::FileRef* out)
{
    if (f.isNull())
    {
        return true;
    }

    if (!f.isObject())
    {
        return false;
    }

    *out = { str(f["name"]), str(f["sha256"]) };

    const auto hex = [](char ch)
    {
        return (ch >= '0' && ch <= '9') || (ch >= 'a' && ch <= 'f');
    };

    return fleet::Fetch::validName(out->name) && out->sha256.size() == 64 && std::ranges::all_of(out->sha256, hex);
}

} // namespace updraft::agent
