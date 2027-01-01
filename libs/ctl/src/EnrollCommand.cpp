#include "EnrollCommand.h"

#include "updraft/agent_config/AgentConfig.h"
#include "updraft/base/Fs.h"
#include "updraft/base/Text.h"
#include "updraft/keys/KnownFleet.h"
#include "updraft/legacy/Config.h"

#include <iostream>

using updraft::base::CommandLine;
using updraft::base::Fs;
using updraft::base::Json;
using updraft::base::Text;

namespace
{

constexpr int kOk = 0;
constexpr int kFail = 1;
constexpr int kUsage = 2;

const char* const kText =
    "usage: updraftctl fleet init [--server URL [--code CODE]] [--policy-repo OWNER/REPO | --source URL] [--product NAME[=OWNER/REPO] ...]\n"
    "                             [--root ROOT.pem] [--group NAME ...] [-o agent.json]\n"
    "       updraftctl fleet init --old --server http://SERVER:PORT [--code CODE] [...] [-o config.jsn]\n"
    "       Writes a config for updraftd. Commands, scripts, telemetry and the like are in it, switched off; fleet settings can switch them on.\n";

} // namespace

CommandLine EnrollCommand::options()
{
    CommandLine line("updraftctl fleet init", "A config for the agent");

    line.add({ "policy-repo", "owner/repo", "The GitHub repository with the approved policy", "" })
        .add(
        {
            "source", "url",
            "Instead of GitHub: the https address (or file:///) of the update folder (default: the fleet server's)",
            ""
        })
        .add(
        {
            "product",
            "name[=owner/repo]",
            "A product to keep up to date, and its repository on GitHub (repeatable)",
            "",
            {},
            true
        })
        .add({ "root", "file", "The fleet's root certificate (default: the one of `updraftctl fleet trust`)", "" })
        .add({ "server", "url", "The fleet server to report to", "" })
        .add(
        {
            "code", "code", "The machine joins the fleet with it at its first start (updraftctl fleet enroll-code)", ""
        })
        .add({ "group", "name", "A host group (repeatable)", "", {}, true })
        .add(
            {
                "old", "",
                "A config.jsn for Windows 3.1 to 8.1, System 6 to Mac OS 9 or old Mac OS X; the server's port is that of --old-clients-port",
                ""
            })
        .add({ "out", "file", "The file to write", "agent.json", { "o" } });
    return line;
}

int EnrollCommand::bad(const std::string& why)
{
    std::cerr << "error: " << why << "\n" << kText;
    return kUsage;
}

int EnrollCommand::run(const std::vector<std::string>& args)
{
    CommandLine line = options();

    std::string why;
    if (!line.parse(args, &why))
    {
        return bad(why);
    }

    if (line.helpRequested())
    {
        std::cout << kText << "\n" << line.helpText();
        return kOk;
    }

    return EnrollCommand(line).write();
}

int EnrollCommand::write() const
{
    std::string why;
    Json json;
    const bool old = m_p.isSet("old");

    if (!(old ? forOld(&json, &why) : forAgent(&json, &why)))
    {
        return bad(why);
    }

    const std::string file = old && !m_p.isSet("out") ? "config.jsn" : m_p.value("out");

    if (const int code = save(json.dump(2) + "\n", file); code != kOk)
    {
        return code;
    }

    std::cout << "wrote " << file << "\n"
              << (old ? "It goes beside the client on that computer.\n"
                      : "On the machine: updraftd install-service --config " + file + " --system\n");
    return kOk;
}

int EnrollCommand::save(const std::string& text, const std::string& file) const
{
    std::string why;

    if (Fs::existsAny(file))
    {
        std::cerr << "error: " << file << " is there already; it is left as it is\n";
        return kFail;
    }

    if (Fs::writeFileAtomic(file, text, Fs::Access::Private, &why))
    {
        return kOk;
    }

    std::cerr << "error: " << why << "\n";
    return kFail;
}

bool EnrollCommand::forAgent(Json* o, std::string* why) const
{
    if (!where(o, why) || !rootCertificate(o, why))
    {
        return false;
    }

    products(o);
    report(o);
    o->set("host_groups", groups());
    switchedOff(o);
    return updraft::agent::AgentConfig::fromJson(o->dump(), why).has_value();
}

// Updates and the fleet server are at one address there: updraftfleetd --old-clients-port.
bool EnrollCommand::forOld(Json* o, std::string* why) const
{
    using namespace updraft::legacy;

    if (m_p.isSet("policy-repo"))
    {
        *why = "old systems get updates from a folder or over http, not from GitHub";

        return false;
    }

    if (!m_p.isSet("server"))
    {
        *why = "say where the fleet server is: --server http://SERVER:PORT, with the port of its --old-clients-port";

        return false;
    }

    if (!rootCertificate(o, why))
    {
        return false;
    }

    o->set("source", Json().set("url", m_p.isSet("source") ? m_p.value("source") : serverUrl() + "/updates"));
    o->set("report", Json().set("url", serverUrl()).set("commands", true).set("identify", true));

    if (m_p.isSet("code"))
    {
        o->set("enroll_code", m_p.value("code"));
    }

    products(o);
    o->set("host_groups", groups());
    return Config::fromJson(o->dump(), Paths(Paths::Style::Windows), why).has_value();
}

Json EnrollCommand::groups() const
{
    Json groups = Json::Array{};

    for (const std::string& g : m_p.values("group"))
    {
        groups.push(g);
    }

    return groups;
}

bool EnrollCommand::where(Json* o, std::string* why) const
{
    const bool github = m_p.isSet("policy-repo");
    const bool folder = m_p.isSet("source");
    const bool server = m_p.isSet("server");

    if ((github && folder) || (!github && !folder && !server))
    {
        *why = "say where updates come from: --server, --policy-repo or --source";

        return false;
    }

    if (m_p.isSet("code") && !server)
    {
        *why = "a code is for a fleet server: give --server";

        return false;
    }

    if (m_p.isSet("code"))
    {
        o->set("enroll_code", m_p.value("code"));
    }

    if (github)
    {
        o->set("policy_repo", m_p.value("policy-repo"));
    }
    else
    {
        o->set("source",
               Json().set("kind", "https").set("url", folder ? m_p.value("source") : serverUrl() + "/updates/"));
    }

    return true;
}

bool EnrollCommand::rootCertificate(Json* o, std::string* why) const
{
    using updraft::certs::Certificate;
    auto root = updraft::keys::KnownFleet::shared().root();

    if (m_p.isSet("root"))
    {
        const auto pem = Fs::readFile(m_p.value("root"), Certificate::kMaxPem, why);

        root = pem ? Certificate::parseRoot(*pem, why) : std::nullopt;

        if (!root)
        {
            return false;
        }
    }

    if (!root)
    {
        *why = "this computer does not know your fleet's root certificate: give it with --root ROOT.pem";

        return false;
    }

    o->set("root_certificate", root->text());
    return true;
}

void EnrollCommand::products(Json* o) const
{
    Json list = Json::Array{};

    for (const std::string& g : m_p.values("product"))
    {
        const std::size_t eq = g.find('=');
        Json json = Json().set("name", g.substr(0, eq)).set("channel", "stable");

        if (eq != std::string::npos)
        {
            json.set("repo", g.substr(eq + 1));
        }

        list.push(json);
    }

    o->set("products", list);
}

std::string EnrollCommand::serverUrl() const
{
    std::string url = m_p.value("server");

    if (url.ends_with("/v1/report"))
    {
        url.erase(url.size() - 10);
    }

    while (url.ends_with('/'))
    {
        url.pop_back();
    }

    return url;
}

void EnrollCommand::report(Json* o) const
{
    if (!m_p.isSet("server"))
    {
        return;
    }

    Json json = Json()
                    .set("url", serverUrl() + "/v1/report")
                    .set("commands", false)
                    .set("telemetry", false)
                    .set("identify", true)
                    .set("posture", false)
                    .set("live", false)
                    .set("install_logs", false)
                    .set("software", false)
                    .set("requests", false);

    o->set("report", json);
}

void EnrollCommand::switchedOff(Json* o)
{
    for (const char* what :
    {
        "scripts", "downloads", "collect", "os_updates", "vms", "desktop", "terminal", "manage", "files", "restart",
        "netboot"
    })
    {
        o->set(what, Json().set("enabled", false));
    }

    o->set("wake", Json().set("send", false));
}
