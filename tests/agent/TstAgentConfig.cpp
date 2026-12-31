// The agent config parser against a corpus: every field it produces (or the error) for each input, compared with the
// results the Qt parser gave before the std port (data/agent_config.golden). Set UPDRAFT_WRITE_GOLDEN=<path> to
// write the current results instead of comparing.
#include "support/Env.h"
#include "support/File.h"
#include "support/RootText.h"
#include "support/Test.h"
#include "support/Url.h"
#include "updraft/agent_config/AgentConfig.h"
#include "updraft/agent_config/ProductConfig.h"
#include "updraft/base/AppPaths.h"
#include "updraft/base/Fs.h"
#include "updraft/base/Platform.h"

#include <fstream>
#include <iostream>
#include <sstream>
#include <string>

using namespace updraft;
using namespace updraft::agent;

namespace
{

// One spelling for the field types: strings as they are, URLs encoded (empty when unset).
std::string S(const std::string& s)
{
    return s;
}

std::string S(const char* s)
{
    return s;
}

std::string S(const ::updraft::test::Url& u)
{
    return u.isEmpty() ? std::string() : u.toEncoded();
}

template <class List>
std::string L(const List& l)
{
    std::string out = "[";

    for (const auto& x : l)
    {
        out += (out.size() > 1 ? "|" : "") + S(x);
    }

    return out + "]";
}

std::string B(bool b)
{
    return b ? "true" : "false";
}

std::string W(const MaintenanceWindow& w)
{
    std::string text;

    for (int x : w.days)
    {
        text += std::to_string(x);
    }

    return w.enabled ? std::to_string(w.startMinute) + "-" + std::to_string(w.endMinute) + "/" + text : "off";
}

std::string Sch(const InstallSchedule& s)
{
    return (s.notBefore ? std::to_string(
                              std::chrono::duration_cast<std::chrono::seconds>(s.notBefore->time_since_epoch()).count())
                        : "-") +
           "," + W(s.slot);
}

std::string Def(const std::string& v, const std::string& def)
{
    return v == def ? "<default>" : v;
}

std::string dump(const AgentConfig& c)
{
    std::ostringstream out;

    out << "scope=" << (c.scope == Scope::User ? "user" : "system") << "\n";
    out << "stateDir=" << Def(S(c.stateDir), base::AppPaths::stateDir(c.scope)) << "\n";
    out << "policyRepo=" << c.policyRepo.toString() << " path=" << S(c.policyPath) << " ref=" << S(c.policyRef) << "\n";
    out << "root=" << (c.rootCertificate.empty() ? "none" : "given")
        << " machineId=" << Def(S(c.machineId), base::Platform::machineId()) << "\n";
    out << "hostGroups=" << L(c.hostGroups) << " platform=" << Def(S(c.platform), base::Platform::currentPlatformId())
        << "\n";
    out << "source=" << S(c.source.kind) << " " << S(c.source.url) << " auth=" << S(c.source.authorization) << "\n";
    out << "report=" << S(c.report.url) << " state=" << B(c.report.state) << " telemetry=" << B(c.report.telemetry)
        << " identify=" << B(c.report.identify) << " commands=" << B(c.report.commands)
        << " label=" << S(c.report.label) << "\n";
    out << "external=" << B(c.externalInstallers.enabled) << " " << B(c.externalInstallers.withoutGrant)
        << " packages=" << B(c.osPackages.enabled) << " " << B(c.osPackages.remove) << " portal=" << B(c.portal.enabled)
        << "\n";
    out << "keep=" << c.keepPackages << " undo=" << c.undoWindowHours << " interval=" << c.checkIntervalMinutes
        << " jitter=" << c.jitterPercent << " startup=" << c.startupDelayMs << " metered=" << B(c.deferOnMetered)
        << " maxBps=" << c.maxBytesPerSec << "\n";
    out << "window=" << W(c.maintenanceWindow) << " schedule=" << Sch(c.installSchedule) << " mode=" << S(c.installMode)
        << "\n";
    out << "proxy="
        << (c.proxy ? std::to_string(int(c.proxy->type)) + " " + c.proxy->host + ":" + std::to_string(c.proxy->port) +
                          " " + c.proxy->user + ":" + c.proxy->password
                    : "-")
        << "\n";
    out << "ipc=" << Def(S(c.ipcName), base::AppPaths::ipcSocketName(c.scope)) << " github=" << c.github.apiBase
        << " token=" << c.github.token << "\n";
    out << "swap=" << S(c.swapHelper) << " restart=" << L(c.selfRestartCommand) << " stop=" << L(c.selfStopCommand)
        << " pid=" << c.selfAgentPid << "\n";

    for (const ProductConfig& p : c.products)
    {
        out << "product " << S(p.name) << " repo=" << p.repo.toString() << " channel=" << S(p.channel)
            << " dir=" << S(p.installDir) << " tag=" << S(p.tagPrefix) << " health=" << L(p.healthCheck)
            << " healthMs=" << p.healthCheckTimeoutMs << " mode=" << S(p.installMode)
            << " schedule=" << Sch(p.installSchedule) << " self=" << B(p.self) << " confirm=" << p.selfConfirmMs
            << " swapTimeout=" << p.selfSwapTimeoutMs << "\n";
    }

    return out.str();
}

const std::vector<std::pair<const char*, std::string>>& corpus()
{
    // The base keys a case sets itself are left out of the base (the Qt parser read the last of two the same).
    const auto one = [](const std::string& extra)
    {
        std::string text;

        const std::vector<std::string> base =
        {
            R"("policy_repo":"acme/policy")", R"("root_certificate":")" UPDRAFT_TEST_ROOT R"(")",
            R"("machine_id":"m1")", R"("platform":"linux-x64")", R"("state_dir":"/s")", R"("ipc_name":"ipc")"
        };

        for (const std::string& kv : base)
        {
            const std::string key = kv.substr(0, kv.find(':') + 1);
            if (extra.find(key) == std::string::npos)
            {
                text += (text.empty() ? "" : ",") + kv;
            }
        }

        return "{" + text + (extra.empty() ? "" : "," + extra) + "}";
    };

    static const std::vector<std::pair<const char*, std::string>> cases =
    {
        {
            "minimal",
            one("")
        },
        {
            "defaults",
            R"({"policy_repo":"acme/policy","root_certificate":")" UPDRAFT_TEST_ROOT R"("})"
        },
        {
            "userScope",
            R"({"scope":"user","policy_repo":"acme/policy","root_certificate":")" UPDRAFT_TEST_ROOT R"("})"
        },
        {
            "badScope",
            one(R"("scope":"other")")
        },
        {
            "scopeNotString",
            one(R"("scope":3)")
        },
        {
            "notJson",
            "{"
        },
        {
            "rootArray",
            "[1,2]"
        },
        {
            "empty",
            ""
        },
        {
            "noKey",
            R"({"policy_repo":"acme/policy"})"
        },
        {
            "keyNotString",
            one(R"("root_certificate":5)")
        },
        {
            "badRepo",
            R"({"policy_repo":"acme","root_certificate":")" UPDRAFT_TEST_ROOT R"("})"
        },
        {
            "emptyStateDir",
            one(R"("state_dir":"")")
        },
        {
            "stateDirNumber",
            one(R"("state_dir":5)")
        },
        {
            "numbers",
            one(R"("keep_packages":0,"undo_window_hours":-3,"check_interval_minutes":0,"jitter_percent":90)")
        },
        {
            "numbersFraction",
            one(R"("keep_packages":2.5,"check_interval_minutes":1e10,"jitter_percent":"7","undo_window_hours":true)")
        },
        {
            "numbersNegJitter",
            one(R"("jitter_percent":-5,"keep_packages":7)")
        },
        {
            "maxBps",
            one(R"("max_bytes_per_sec":1048576.7)")
        },
        {
            "maxBpsNegative",
            one(R"("max_bytes_per_sec":-5)")
        },
        {
            "maxBpsString",
            one(R"("max_bytes_per_sec":"5")")
        },
        {
            "metered",
            one(R"("defer_on_metered":false)")
        },
        {
            "meteredNumber",
            one(R"("defer_on_metered":0)")
        },
        {
            "hostGroups",
            one(R"("host_groups":["a","b",3,""])")
        },
        {
            "hostGroupsNotArray",
            one(R"("host_groups":"a")")
        },
        {
            "modes",
            one(R"("install_mode":"ask")")
        },
        {
            "badMode",
            one(R"("install_mode":"later")")
        },
        {
            "modeNumber",
            one(R"("install_mode":1)")
        },
        {
            "window",
            one(R"("maintenance_window":{"start":"02:00","end":"05:00","days":["mon","sun"]})")
        },
        {
            "badWindow",
            one(R"("maintenance_window":{"start":"25:00","end":"05:00"})")
        },
        {
            "schedule",
            one(R"("install_schedule":{"days":["sat"],"at":"03:00","duration_minutes":60})")
        },
        {
            "badSchedule",
            one(R"("install_schedule":{"at":"x"})")
        },
        {
            "proxy",
            one(R"("proxy":"http://u:p%40w@proxy.example:3128")")
        },
        {
            "proxySocks",
            one(R"("proxy":"socks5://10.0.0.1:1080")")
        },
        {
            "badProxy",
            one(R"("proxy":"ftp://x")")
        },
        {
            "githubApi",
            one(R"("github_api":"https://GHE.Example.com/api/v3","github_token":"t0k")")
        },
        {
            "githubApiLocal",
            one(R"("github_api":"http://127.0.0.1:8080/")")
        },
        {
            "githubApiHttp",
            one(R"("github_api":"http://ghe.example.com")")
        },
        {
            "githubApiBad",
            one(R"("github_api":"not a url")")
        },
        {
            "swap",
            one(R"("swap_helper":"/x/updraft-swap","self_restart_command":["launchctl","kickstart"],"self_stop_command":["a",1])")
        },
        {
            "sourceHttps",
            one(R"("source":{"kind":"https","url":"HTTPS://Updates.Example.COM/base/","authorization":"Bearer x"})")
        },
        {
            "sourceFile",
            one(R"("source":{"kind":"https","url":"file:///srv/mirror"})")
        },
        {
            "sourceLocal",
            one(R"("source":{"kind":"https","url":"http://localhost:8080/x"})")
        },
        {
            "sourceHttp",
            one(R"("source":{"kind":"https","url":"http://updates.example.com/x"})")
        },
        {
            "sourceUserinfo",
            one(R"("source":{"kind":"https","url":"https://u:p@updates.example.com/"})")
        },
        {
            "sourceQuery",
            one(R"("source":{"kind":"https","url":"https://updates.example.com/?q=1"})")
        },
        {
            "sourceFragment",
            one(R"("source":{"kind":"https","url":"https://updates.example.com/#f"})")
        },
        {
            "sourceRelative",
            one(R"("source":{"kind":"https","url":"/srv/mirror"})")
        },
        {
            "sourceEmptyUrl",
            one(R"("source":{"kind":"https"})")
        },
        {
            "sourceAuthNewline",
            one(R"("source":{"kind":"https","url":"https://u.example.com","authorization":"a\nb"})")
        },
        {
            "sourceBadKind",
            one(R"("source":{"kind":"ftp"})")
        },
        {
            "sourceGithub",
            one(R"("source":{"kind":"github","url":"https://ignored.example.com"})")
        },
        {
            "sourceNotObject",
            one(R"("source":"https://x")")
        },
        {
            "sourceHttpsNoRepo",
            R"({"root_certificate":")" UPDRAFT_TEST_ROOT
            R"(","source":{"kind":"https","url":"https://u.example.com"},"products":[{"name":"app"}]})"
        },
        {
            "report",
            one(R"("report":{"url":"https://fleet.example.com/r","token":"tok","state":false,"telemetry":true,"identify":true,"commands":true,"label":"Desk 1"})")
        },
        {
            "reportLocal",
            one(R"("report":{"url":"http://127.0.0.1:9000/r"})")
        },
        {
            "reportHttp",
            one(R"("report":{"url":"http://fleet.example.com/r"})")
        },
        {
            "reportUserinfo",
            one(R"("report":{"url":"https://a:b@fleet.example.com/r"})")
        },
        {
            "reportEmpty",
            one(R"("report":{})")
        },
        {
            "reportQuery",
            one(R"("report":{"url":"https://fleet.example.com/r?x=1"})")
        },
        {
            "reportLabelLong",
            one(R"("report":{"url":"https://f.example.com","label":"0123456789012345678901234567890123456789012345678901234567890"})")
        },
        {
            "reportLabel60",
            one(R"("report":{"url":"https://f.example.com","label":"012345678901234567890123456789012345678901234567890123456789"})")
        },
        {
            "reportLabelEmoji",
            one(R"("report":{"url":"https://f.example.com","label":"0123456789012345678901234567890123456789012345678901234567😀"})")
        },
        {
            "reportLabelNewline",
            one(R"("report":{"url":"https://f.example.com","label":"a\nb"})")
        },
        {
            "reportBoolsAsNumbers",
            one(R"("report":{"url":"https://f.example.com","state":0,"telemetry":1})")
        },
        {
            "software",
            one(R"("external_installers":{"enabled":false,"without_grant":true},"os_packages":{"remove":false},"portal":{"enabled":false})")
        },
        {
            "products",
            one(R"("products":[{"name":"app","repo":"acme/app","channel":"beta","install_dir":"/opt/app","tag_prefix":"","health_check":["/bin/true","x"],"health_check_timeout_ms":5000,"install_mode":"download-only","install_schedule":{"at":"04:00"},"self":true,"self_confirm_ms":100,"self_swap_timeout_ms":200}])")
        },
        {
            "productDefaults",
            one(R"("products":[{"name":"app","repo":"acme/app"}])")
        },
        {
            "productSelfTimeouts",
            one(R"("products":[{"name":"app","repo":"acme/app","self_confirm_ms":0,"self_swap_timeout_ms":99999999}])")
        },
        {
            "productNoName",
            one(R"("products":[{"repo":"acme/app"}])")
        },
        {
            "productBadRepo",
            one(R"("products":[{"name":"app","repo":"acme"}])")
        },
        {
            "productNotObject",
            one(R"("products":["app"])")
        },
        {
            "productBadMode",
            one(R"("products":[{"name":"app","repo":"acme/app","install_mode":"x"}])")
        },
        {
            "productBadSchedule",
            one(R"("products":[{"name":"app","repo":"acme/app","install_schedule":{"days":["xyz"]}}])")
        },
        {
            "productStaticBadName",
            R"({"root_certificate":")" UPDRAFT_TEST_ROOT
            R"(","source":{"kind":"https","url":"https://u.example.com"},"products":[{"name":"a/b"}]})"
        },
        {
            "productHealthTimeoutFraction",
            one(R"("products":[{"name":"app","repo":"acme/app","health_check_timeout_ms":1.5}])")
        },
        {
            "duplicateKey",
            one(R"("keep_packages":2,"keep_packages":5)")
        },
        {
            "labelEmoji61",
            one(R"("report":{"url":"https://f.example.com","label":"01234567890123456789012345678901234567890123456789012345678😀"})")
        },
        {
            "urlSpace",
            one(R"("source":{"kind":"https","url":"https://u.example.com/a b"})")
        },
        {
            "urlPort",
            one(R"("source":{"kind":"https","url":"https://u.example.com:443/a"})")
        },
        {
            "unknownKeys",
            one(R"("whatever":[1,2,{"x":null}])")
        },
        {
            "nullValues",
            one(R"("policy_path":null,"policy_ref":null,"channel":null)")
        },
        {
            "policyPathRef",
            one(R"("policy_path":"p/c.json","policy_ref":"release")")
        },
    };

    return cases;
}

// Either parser signature (the Qt one before the port, the std one after).
template <class C = AgentConfig>
std::string result(const std::string& json)
{
    std::optional<C> c;
    std::string err;

    if constexpr (requires(std::string* e) { C::fromJson(std::string(), e); })
    {
        std::string qerr;

        c = C::fromJson(json, &qerr);
        err = qerr;
    }
    else
    {
        c = C::fromJson(json, &err);
    }

    return c ? dump(*c) : "ERROR: " + err + "\n";
}

std::string all()
{
    std::string out;

    for (const auto& [name, json] : corpus())
    {
        out += "== " + std::string(name) + "\n" + result(json);
    }

    return out;
}

std::map<std::string, std::string> sections(const std::string& text)
{
    std::map<std::string, std::string> m;

    std::istringstream in(text);
    std::string line;
    std::string name;
    while (std::getline(in, line))
    {
        if (line.rfind("== ", 0) == 0)
        {
            name = line.substr(3);
            m[name];
            continue;
        }

        m[name] += line + "\n";
    }

    return m;
}

}

class TstAgentConfig
{
public:
    // Off unless it is asked for by name: report.telemetry does not bring it along.
    void postureIsItsOwnOptIn()
    {
        const auto posture = [](const std::string& extra)
        {
            std::string why;
            const auto cfg = AgentConfig::fromJson(R"({"policy_repo":"a/b","root_certificate":")" UPDRAFT_TEST_ROOT
                                                   R"(","report":{"url":"https://f.example.com")" +
                                                       extra + "}}",
                                                   &why);

            REQUIRE_MESSAGE(cfg, why.c_str());
            return cfg->report.posture;
        };

        REQUIRE(!posture(""));
        REQUIRE(!posture(R"(,"telemetry":true,"identify":true)"));
        REQUIRE(!posture(R"(,"posture":"yes")"));
        REQUIRE(posture(R"(,"posture":true)"));
    }

    // As identify, unless it is said by itself.
    void detailsFollowIdentify()
    {
        const auto details = [](const std::string& extra)
        {
            std::string why;
            const auto cfg = AgentConfig::fromJson(R"({"policy_repo":"a/b","root_certificate":")" UPDRAFT_TEST_ROOT
                                                   R"(","report":{"url":"https://f.example.com")" +
                                                       extra + "}}",
                                                   &why);

            REQUIRE_MESSAGE(cfg, why.c_str());
            return cfg->report.details;
        };

        REQUIRE(!details(R"(,"telemetry":true)"));
        REQUIRE(details(R"(,"identify":true)"));
        REQUIRE(!details(R"(,"identify":true,"details":false)"));
        REQUIRE(details(R"(,"identify":false,"details":true)"));
    }

    void matchesTheGolden()
    {
        if (const std::string out = ::updraft::test::Env::get("UPDRAFT_WRITE_GOLDEN"); !out.empty())
        {
            std::ofstream(out, std::ios::binary) << all();
            UPDRAFT_SKIP("golden written");
        }

        ::updraft::test::File f(std::string(UPDRAFT_SOURCE_DIR "/tests/agent/data/agent_config.golden"));

        REQUIRE(f.open(::updraft::test::File::ReadOnly));

        // A platform named in a file reads as the default on a machine that is one.
        std::string golden = f.readAll();

        const std::string named = " platform=" + base::Platform::currentPlatformId() + "\n";
        for (std::size_t at; (at = golden.find(named)) != std::string::npos;)
        {
            golden.replace(at, named.size(), " platform=<default>\n");
        }

        const auto want = sections(golden);
        const auto got = sections(all());

        UPDRAFT_COMPARE(got.size(), want.size());

        std::string diff;

        for (const auto& [name, text] : want)
        {
            if (!got.count(name) || got.at(name) != text)
            {
                diff += "== " + name + "\nwant:\n" + text + "got:\n" + (got.count(name) ? got.at(name) : "(missing)\n");
            }
        }

        REQUIRE_MESSAGE(diff.empty(), diff.c_str());
    }

    // Packages with a grant may be installed and removed unless the owner says no; upgrading everything goes past the
    // grants and needs a yes.
    void osPackagesGate()
    {
        const auto read = [](const std::string& extra, std::string* err)
        {
            return AgentConfig::fromJson(R"({"policy_repo":"acme/policy","root_certificate":")" UPDRAFT_TEST_ROOT
                                         R"(","machine_id":"m1","platform":"linux-x64",)"
                                         R"("state_dir":"/s","ipc_name":"ipc")" +
                                             extra + "}",
                                         err);
        };

        std::string err;
        auto content = read("", &err);

        REQUIRE(content);
        REQUIRE((content->osPackages.enabled && content->osPackages.remove && !content->osPackages.upgrade &&
                 content->externalInstallers.enabled && content->portal.enabled));
        REQUIRE((!content->report.software && !content->report.requests));
        REQUIRE(!content->guestTools.autoInstall);
        content = read(R"(,"os_packages":{"remove":false,"timeout_minutes":5},"guest_tools":{"auto":true})", &err);
        REQUIRE_MESSAGE(content, err);
        REQUIRE(!content->osPackages.remove);
        REQUIRE(read(R"(,"os_packages":{"enabled":true,"upgrade":true})", &err)->osPackages.upgrade);
        REQUIRE(!content->osUpdates.enabled); // package updates are no yes to the system's own

        const auto up = read(R"(,"os_updates":{"enabled":true,"timeout_minutes":30})", &err);

        REQUIRE_MESSAGE(up, err);
        REQUIRE((up->osUpdates.enabled && up->osUpdates.timeoutMinutes == 30));
        UPDRAFT_COMPARE(content->osPackages.manager, std::string("auto"));
        UPDRAFT_COMPARE(content->osPackages.timeoutMinutes, 5);
        REQUIRE(content->guestTools.autoInstall);

        const std::vector<std::pair<std::string, std::string>> bad =
        {
            {
                R"(,"os_updates":{"timeout_minutes":0})",
                "os_updates.timeout_minutes must be"
            },
            {
                R"(,"os_packages":{"manager":"pacman"})",
                "os_packages.manager must be"
            },
            {
                R"(,"os_packages":{"timeout_minutes":0})",
                "os_packages.timeout_minutes must be 1 to 1440"
            },
        };

        for (const auto& [extra, expect] : bad)
        {
            REQUIRE_MESSAGE(!read(extra, &err), extra);
            REQUIRE_MESSAGE(err.find(expect) != std::string::npos, err);
        }

        // a package product: kept apart from the release products, and only while the owner has packages on
        const std::string gateOn = R"(,"os_packages":{"enabled":true})";

        content = read(
            gateOn +
                R"(,"products":[{"name":"vm-tools","package":{"name":"open-vm-tools"},"health_check":["/usr/bin/vmware-toolbox-cmd","-v"]}])",
            &err);
        REQUIRE_MESSAGE(content, err);
        REQUIRE(content->products.empty());
        UPDRAFT_COMPARE(content->packageProducts.size(), std::size_t(1));
        UPDRAFT_COMPARE(content->packageProducts[0].package, std::string("open-vm-tools"));
        UPDRAFT_COMPARE(content->packageProducts[0].healthCheck.size(), std::size_t(2));

        const std::vector<std::pair<std::string, std::string>> badProducts =
        {
            {
                R"(,"os_packages":{"enabled":false},"products":[{"name":"t","package":{"name":"open-vm-tools"}}])",
                "os_packages is off"
            },
            {
                gateOn + R"(,"products":[{"name":"t","package":{"name":"-x"}}])",
                "package.name must be a package name"
            },
            {
                gateOn + R"(,"products":[{"name":"t","repo":"a/b","package":{"name":"open-vm-tools"}}])",
                "has no repo"
            },
            {
                gateOn + R"(,"products":[{"name":"t","package":{"name":"open-vm-tools"}},{"name":"t","repo":"a/b"}])",
                "cannot share a name"
            },
        };

        for (const auto& [extra, expect] : badProducts)
        {
            REQUIRE_MESSAGE(!read(extra, &err), extra);
            REQUIRE_MESSAGE(err.find(expect) != std::string::npos, err);
        }
    }

    // The console's command for joining, "updraftd enroll --server ... --code ...", names no file.
    void theSettingsFileIsWhereTheInstallersPutIt()
    {
        const std::string machine = base::AppPaths::configFile(base::AppPaths::Scope::System);
        const std::string own = base::AppPaths::configFile(base::AppPaths::Scope::User);

#if defined(__APPLE__)
        CHECK(machine == "/Library/Application Support/Updraft/agent.json");
#elif defined(__linux__)
        CHECK(machine == "/etc/updraft/agent.json");
#elif defined(__HAIKU__)
        CHECK(machine == "/boot/system/settings/updraft/agent.json");
#endif
        CHECK(own != machine);
        CHECK(base::Fs::isAbsolute(own));
    }
};

UPDRAFT_CASE(TstAgentConfig, theSettingsFileIsWhereTheInstallersPutIt)
UPDRAFT_CASE(TstAgentConfig, postureIsItsOwnOptIn)
UPDRAFT_CASE(TstAgentConfig, detailsFollowIdentify)
UPDRAFT_CASE(TstAgentConfig, matchesTheGolden)
UPDRAFT_CASE(TstAgentConfig, osPackagesGate)
