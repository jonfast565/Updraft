#include "updraft/agent/NetbootConfig.h"
#include "updraft/certs/Certificate.h"
#include "updraft/base/Fs.h"
#include "updraft/fleet/Command.h"

#include <algorithm>
#include <cctype>
#include <filesystem>

namespace updraft::agent
{

using base::Json;
namespace fs = std::filesystem;

namespace
{

bool refuse(std::string* why, const std::string& msg)
{
    if (why)
    {
        *why = msg;
    }

    return false;
}

std::string str(const Json& v, const std::string& def = {})
{
    return v.isString() ? v.asString() : def;
}

// The reader of the "netboot" object, one part per step.
class NetbootReader
{
public:
    NetbootReader(const Json& o, NetbootConfig* c, std::string* why)
        : m_o(o),
          m_c(c),
          m_why(why)
    {}

    bool read()
    {
        using Step = bool (NetbootReader::*)();

        static const Step steps[] =
        {
            &NetbootReader::network, &NetbootReader::services, &NetbootReader::agent, &NetbootReader::windows
        };

        return std::all_of(std::begin(steps), std::end(steps),
                           [this](auto step)
                           {
                               return (this->*step)();
                           });
    }

private:
    bool network()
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

    // The helper's own file says what the network is: a second word here could only disagree with it.
    bool nothingOfTheHelpers()
    {
        std::vector<std::string> keys = boot_net::BootNetwork::keys();
        keys.insert(keys.end(), { "dnsmasq", "work_dir" });

        for (const std::string& key : keys)
        {
            if (key != "dhcp" && m_o.contains(key))
            {
                return refuse(m_why,
                              "netboot." + key +
                                  " is the boot helper's to know (sudo updraft-boot-helper install): leave it out");
            }
        }

        return true;
    }

    bool services()
    {
        m_c->dnsmasq = str(m_o["dnsmasq"]);
        m_c->reportClients = m_o["report_clients"].isBool() && m_o["report_clients"].asBool();
        return m_c->dnsmasq.empty() || base::Fs::isAbsolute(m_c->dnsmasq) ||
               refuse(m_why, "netboot.dnsmasq must be an absolute path");
    }

    bool agent()
    {
        const Json& a = m_o["agent_config"];

        if (a.isNull())
        {
            return true;
        }

        if (!a.isObject() || !certs::Certificate::parseRootText(a["root_certificate"].asString(), nullptr))
        {
            return refuse(m_why, "netboot.agent_config must be an agent config object with its root_certificate");
        }

        m_c->agentConfig = a;
        return true;
    }

    bool windows()
    {
        const Json& w = m_o["windows"];

        if (w.isNull())
        {
            return true;
        }

        WindowsSource& s = m_c->windows;

        if (!w.isObject() || !file(w["wimboot_arm64"], &s.wimbootArm64) || !file(w["wimboot_amd64"], &s.wimbootAmd64))
        {
            return refuse(
                m_why,
                "netboot.windows.wimboot_arm64 and .wimboot_amd64 must be {name, sha256} of files in the downloads folder");
        }

        if (s.wimbootArm64.empty() && s.wimbootAmd64.empty())
        {
            return refuse(m_why, "netboot.windows must pin wimboot_arm64 and/or wimboot_amd64");
        }

        s.share = str(w["share"]);
        s.shareUser = str(w["share_user"]);
        s.sharePassword = str(w["share_password"]);
        s.sharePort = w["share_port"].isNumber() ? int(w["share_port"].integer().value_or(-1)) : 0;

        if (!WindowsSource::validShare(s.share))
        {
            return refuse(m_why, "netboot.windows.share must be \\\\host\\name");
        }

        if (s.sharePort < 0 || s.sharePort > 65535)
        {
            return refuse(m_why, "netboot.windows.share_port must be a port number");
        }

        if (s.shareUser.empty() || s.sharePassword.empty() || !WindowsSource::cmdSafe(s.shareUser) ||
            !WindowsSource::cmdSafe(s.sharePassword))
        {
            return refuse(
                m_why,
                "netboot.windows.share_user and .share_password must be set, without spaces, quotes or any of % ^ & | < > !");
        }

        return true;
    }

    static bool file(const Json& f, fleet::FileRef* out)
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

        return fleet::Fetch::validName(out->name) && out->sha256.size() == 64 &&
               std::all_of(out->sha256.begin(), out->sha256.end(), hex);
    }

    const Json& m_o;
    NetbootConfig* m_c;
    std::string* m_why;
};

} // namespace

bool WindowsSource::cmdSafe(std::string_view text)
{
    constexpr std::string_view banned = "\"'%^&|<>!` ";
    return !text.empty() && text.size() <= 128 &&
           std::all_of(text.begin(), text.end(),
                       [&](char c)
                       {
                           return c > 0x20 && c < 0x7f && banned.find(c) == std::string_view::npos;
                       });
}

// \\host\name: a host name or IPv4 address, then one share name.
bool WindowsSource::validShare(std::string_view unc)
{
    if (!unc.starts_with("\\\\"))
    {
        return false;
    }

    unc.remove_prefix(2);
    const std::size_t slash = unc.find('\\');

    if (slash == std::string_view::npos || slash == 0)
    {
        return false;
    }

    const std::string_view host = unc.substr(0, slash), name = unc.substr(slash + 1);
    const auto hostChar = [](char c)
    {
        return std::isalnum(static_cast<unsigned char>(c)) || c == '-' || c == '.';
    };

    const auto nameChar = [](char c)
    {
        return std::isalnum(static_cast<unsigned char>(c)) || c == '-' || c == '_' || c == '.' || c == '$';
    };

    return host.size() <= 253 && std::all_of(host.begin(), host.end(), hostChar) && !name.empty() &&
           name.size() <= 80 && std::all_of(name.begin(), name.end(), nameChar);
}

bool NetbootConfig::read(const Json& o, const std::string& stateDir, NetbootConfig* out, std::string* why)
{
    NetbootConfig c;
    c.workDir = str(o["work_dir"], stateDir + "-netboot");
    c.enabled = o["enabled"].isBool() && o["enabled"].asBool();

    if (!o.isObject())
    {
        return refuse(why, "netboot must be an object");
    }

    if (!c.enabled)
    { // nothing else matters while it is off, but nothing else is taken either
        *out = c;
        return true;
    }

    if (!base::Fs::isAbsolute(c.workDir) || c.workDir == stateDir)
    {
        return refuse(why, "netboot.work_dir must be an absolute path outside state_dir");
    }

    if (!NetbootReader(o, &c, why).read())
    {
        return false;
    }

    *out = c;
    return true;
}

} // namespace updraft::agent
