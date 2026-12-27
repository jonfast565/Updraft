// Known vulnerabilities as rules: the order of package versions, how OSV records are read, and what the rules then say
// of a machine, where "cannot tell" is never a pass.
#include "../../apps/updraft-fleet-server/FleetServer.h"
#include "support/Fetch.h"
#include "support/FleetServerTest.h"
#include "support/Process.h"
#include "support/Test.h"
#include "support/TestUtil.h"
#include "support/Wait.h"
#include "updraft/base/Fs.h"
#include "updraft/base/Process.h"
#include "updraft/base/Text.h"
#include "updraft/fleet/PackageVersion.h"
#include "updraft/fleet/RuleEngine.h"
#include "updraft/fleet/RuleLanguage.h"
#include "updraft/fleet/Verdict.h"
#include "updraft/osv/VulnRule.h"

using namespace updraft;
using base::Json;
using fleet::PackageVersion;
using fleet::Verdict;
using osv::Exposure;
using osv::Record;
using osv::VulnRule;
using Scheme = PackageVersion::Scheme;

namespace
{

// Each older than the next.
const std::vector<std::string> kDebian
{
    "1.0~~", "1.0~rc1-1", "1.0", "1.0-1~deb12u1", "1.0-1", "1.0-1+b1", "1.0-1+deb12u1", "1.0-2", "1.0-10", "1.0a-1",
    "1.0+git1-1", "1.0.1-1", "1.9-1", "1.10-1", "3.0.15-1~deb12u1", "3.0.15-1", "20240203", "1:0.1-1",
    "1:0.1-1ubuntu0.1", "2:0"
};

const std::vector<std::string> kRpm
{
    "1.0~rc1-1.el9", "1.0-1.el9", "1.0-1.el9_4", "1.0-1.el9_4.2", "1.0-2.el9", "1.0-10.el9", "1.0^git1-1.el9", "1.0a-1",
    "1.0.1-1", "1.9-1", "1.10-1", "3.0.7-27.el9", "3.0.7-28.el9_4", "1:0.9-1", "1:3.0.7-27.el9", "2:0.1-1"
};

Record record(const std::string& json)
{
    std::string why;
    const auto r = Record::parse(json, &why);
    REQUIRE_MESSAGE(r, why);
    return r->at(0);
}

std::string osvJson(const std::string& id, const std::string& events, const std::string& more = {},
                    const std::string& ecosystem = "Debian:13", const std::string& name = "openssl",
                    const std::string& type = "ECOSYSTEM")
{
    return R"({"id":")" + id + R"(","modified":"2026-12-01T00:00:00Z","affected":[{"package":{"ecosystem":")" +
           ecosystem + R"(","name":")" + name + R"("},"ranges":[{"type":")" + type + R"(","events":[)" + events +
           "]}]" + more + "}]}";
}

std::string span(const Exposure::Span& s)
{
    return (s.from ? (s.from->after ? "(" : "[") + s.from->version : std::string("(")) + ".." +
           (s.to ? s.to->version + (s.to->after ? "]" : ")") : std::string(")"));
}

std::string spans(const std::vector<Exposure::Span>& all)
{
    std::vector<std::string> out;

    for (const auto& s : all)
    {
        out.push_back(span(s));
    }

    return base::Text::join(out, " ");
}

VulnRule::Subject openssl()
{
    return { "Debian:13", "openssl", "libssl3t64" };
}

Json machine(const std::string& version, const std::string& os = "Debian GNU/Linux 13 (trixie)",
             const std::string& manager = "apt")
{
    Json f;
    f.set("os.version", os).set("os.package_manager", manager);

    if (!version.empty())
    {
        f.set("package.libssl3t64.version", version);
    }

    return f;
}

Verdict judge(const std::string& text, const Json& facts)
{
    const auto r = fleet::RuleLanguage::parse(text);
    REQUIRE_MESSAGE(r.ok(), (r.ok() ? std::string() : r.errors[0].message + "\n" + text));
    const std::string printed = fleet::RuleLanguage::print(r.rules);
    const auto again = fleet::RuleLanguage::parse(printed);
    REQUIRE_MESSAGE(again.ok(), printed);
    const Verdict v = fleet::RuleEngine::evaluate(r.rules.at(0), facts, {}).verdict;
    REQUIRE((v == fleet::RuleEngine::evaluate(again.rules.at(0), facts, {}).verdict));
    return v;
}

}

class TstOsv
{
public:
    void versionsInOrder()
    {
        for (const auto& [scheme, list] : { std::pair(Scheme::Debian, kDebian), std::pair(Scheme::Rpm, kRpm) })
        {
            for (std::size_t i = 0; i < list.size(); ++i)
            {
                for (std::size_t j = 0; j < list.size(); ++j)
                {
                    const auto c = PackageVersion::compare(scheme, list[i], list[j]);
                    REQUIRE_MESSAGE(c, (list[i] + " " + list[j]));
                    REQUIRE_MESSAGE((*c < 0) == (i < j), (list[i] + " " + list[j]));
                    REQUIRE_MESSAGE((*c == 0) == (i == j), (list[i] + " " + list[j]));
                }
            }
        }

        UPDRAFT_COMPARE(*PackageVersion::compare(Scheme::Debian, "0:1.0-0", "1.0"), 0);
        UPDRAFT_COMPARE(*PackageVersion::compare(Scheme::Debian, "1.001", "1.1"), 0);
        UPDRAFT_COMPARE(*PackageVersion::compare(Scheme::Rpm, "1.0", "1.0-5.el9"), 0); // any release of it

        for (const char* bad :
             { "", ":1", "x:1", "1:", "1-", "1 2", "1.0|2.0", "5.1-1(none):5.2-1", "1:5.1-11:5.2-1", "1\n2" })
        {
            REQUIRE_MESSAGE(!PackageVersion::validAnywhere(bad), bad);
            REQUIRE(!PackageVersion::compare(Scheme::Rpm, bad, "1"));
        }

        REQUIRE(!PackageVersion::schemeFor("winget"));
        REQUIRE(!PackageVersion::schemeFor("brew"));
    }

    // Where the real tool is there, it has the last word.
    void theSameOrderAsDpkg()
    {
        if (!base::Fs::existsAny("/usr/bin/dpkg"))
        {
            return;
        }

        for (const std::string& a : kDebian)
        {
            for (const std::string& b : kDebian)
            {
                UPDRAFT_COMPARE(
                    base::Process::run("/usr/bin/dpkg", { "--compare-versions", a, "lt", b }, {}).exitCode == 0,
                    *PackageVersion::compare(Scheme::Debian, a, b) < 0);
            }
        }
    }

    void rangesMeetAndMerge()
    {
        const auto made = [](const std::vector<std::string>& records, bool unfixed = false)
        {
            Exposure e("Debian:13", "openssl", *VulnRule::orderFor(openssl()), unfixed);

            for (const std::string& r : records)
            {
                e.add(record(r));
            }

            return e;
        };

        const std::string a = osvJson("A-1", R"({"introduced":"0"},{"fixed":"3.0.15-1"})");
        const std::string b = osvJson("B-1", R"({"introduced":"3.0.10-1"},{"fixed":"3.0.16-1"})");
        UPDRAFT_COMPARE(spans(made({ a, b }).affected()), std::string("(..3.0.16-1)"));
        UPDRAFT_COMPARE(spans(made({ a, b }).safe()), std::string("[3.0.16-1..)"));
        const std::string later =
            osvJson("C-1", R"({"fixed":"3.5.2-1"},{"introduced":"3.5.0-1"})"); // events in any order
        UPDRAFT_COMPARE(spans(made({ a, later }).safe()), std::string("[3.0.15-1..3.5.0-1) [3.5.2-1..)"));
        UPDRAFT_COMPARE(spans(made({ osvJson("D-1", R"({"introduced":"1-1"},{"last_affected":"2-1"})") }).safe()),
                        std::string("(..1-1) (2-1..)"));
        UPDRAFT_COMPARE(spans(made({ osvJson("E-1", R"({"introduced":"0"},{"limit":"2-1"})") }).affected()),
                        std::string("(..2-1)"));
        UPDRAFT_COMPARE(
            spans(made({ osvJson("E-2", R"({"introduced":"0"},{"fixed":"3-1"},{"limit":"2-1"},{"limit":"*"})") })
                      .affected()),
            std::string("(..3-1)"));
        // a listed version outside the range counts as well
        UPDRAFT_COMPARE(
            spans(made({ osvJson("F-1", R"({"introduced":"0"},{"fixed":"2-1"})", R"(,"versions":["1-1","5-1"])") })
                      .safe()),
            std::string("[2-1..5-1) (5-1..)"));

        const std::string open = osvJson("G-1", R"({"introduced":"0"})");
        const std::string odd = osvJson("H-1", R"({"introduced":"0"},{"fixed":"not a version"})");
        const std::string git =
            osvJson("I-1", R"({"introduced":"0"},{"fixed":"abc"})", {}, "Debian:13", "openssl", "GIT");
        const Exposure e = made({ a, open, odd, git });
        UPDRAFT_COMPARE(e.covered(), (std::vector<std::string>{ "A-1" }));
        UPDRAFT_COMPARE(e.unfixed(), (std::vector<std::string>{ "G-1" }));
        UPDRAFT_COMPARE(e.unreadable(), (std::vector<std::string>{ "H-1", "I-1" }));
        REQUIRE(made({ a, open }, true).safe().empty());
        REQUIRE(!made(
        {
            osvJson("J-1", R"({"introduced":"0"})", {}, "Debian:12"),
            osvJson("K-1", R"({"introduced":"0"})", {}, "Debian:13", "curl")
        })
                     .named());
        REQUIRE(made({ osvJson("L-1", R"({"introduced":"0"})", {}, "Debian") }).named()); // every release
        std::string withdrawn = a;
        withdrawn.insert(1, R"("withdrawn":"2026-12-02T00:00:00Z",)");
        REQUIRE(!made({ withdrawn }).named());
    }

    void whatTheRuleSaysOfAMachine()
    {
        const auto r =
            VulnRule::make(openssl(),
            {
                record(osvJson("DSA-1", R"({"introduced":"0"},{"fixed":"3.5.1-1+deb13u1"})")),
                record(osvJson("CVE-2", R"({"introduced":"0"})"))
            });
        REQUIRE_MESSAGE(r.ok(), r.problem);
        REQUIRE(base::Text::contains(r.text, "1 with a fix: DSA-1"));
        REQUIRE(base::Text::contains(r.text, "not checked: CVE-2"));
        REQUIRE(base::Text::contains(r.note, "have no fix"));
        REQUIRE((judge(r.text, machine("3.5.1-1")) == Verdict::Fail));
        REQUIRE((judge(r.text, machine("3.5.1-1+deb13u1")) == Verdict::Pass));
        REQUIRE((judge(r.text, machine("3.10.0-1")) == Verdict::Pass));
        REQUIRE((judge(r.text, machine("3.5.1-1", "Debian GNU/Linux 12 (bookworm)")) ==
                 Verdict::Pass));                                  // another rule's business
        REQUIRE((judge(r.text, machine("")) == Verdict::Unknown)); // the owner doesn't list it
        REQUIRE((judge(r.text, machine("9.9|9.9")) == Verdict::Unknown));
        REQUIRE((judge(r.text, machine("9.9-1", "Debian GNU/Linux 13 (trixie)", "brew")) == Verdict::Unknown));
        Json f = machine("");
        REQUIRE((judge(r.text, f.set("package.libssl3t64.state", "absent")) == Verdict::Pass));
        REQUIRE((judge(r.text, f.set("package.libssl3t64.state", "unknown")) == Verdict::Unknown));
        REQUIRE((judge("rule r: package.libssl3t64.version missing", f) == Verdict::Unknown)); // it may well be there
        REQUIRE((judge("rule r: package.libssl3t64.state == \"installed\"", machine("1-1")) == Verdict::Pass));
        REQUIRE((judge("rule r: package.libssl3t64.version == \"1.1\"", machine("1.10")) == Verdict::Fail));
        REQUIRE((judge("rule r: package.python3.11.version >= \"3.11.2-1\"",
                       Json().set("os.package_manager", "apt").set("package.python3.11.version", "3.11.10-1")) ==
                 Verdict::Pass));
        REQUIRE((judge("rule r: package.libstdc++6.version >= \"14\"",
                       Json().set("os.package_manager", "apt").set("package.libstdc++6.version", "14.2.0-19")) ==
                 Verdict::Pass));
        REQUIRE(!fleet::RuleLanguage::parse("rule r: package.x.version >= 1.0.0").ok());
        REQUIRE(!fleet::RuleLanguage::parse("rule r: package.x.version >= \"1 0\"").ok());
        auto all = openssl();
        all.withUnfixed = true;
        REQUIRE((judge(VulnRule::make(all, { record(osvJson("CVE-2", R"({"introduced":"0"})")) }).text,
                       machine("99-1")) == Verdict::Fail));
    }

    void productsAndNames()
    {
        const VulnRule::Subject acme
        {
            "npm",
            "@acme/app",
            "acme-app",
            true
        };

        const auto r = VulnRule::make(acme,
        {
            record(osvJson("GHSA-1", R"({"introduced":"1.0.0"},{"fixed":"1.10.2"})",
                           {}, "npm", "@acme/app", "SEMVER"))
        });
        REQUIRE_MESSAGE(r.ok(), r.problem);
        const auto with = [&](const std::string& v)
        {
            return judge(r.text, Json().set("product.acme-app.installed", v));
        };

        REQUIRE((with("1.9.0") == Verdict::Fail));
        REQUIRE((with("1.10.2") == Verdict::Pass));
        REQUIRE((with("0.9.0") == Verdict::Pass));
        REQUIRE((judge(r.text, Json().set("x", 1)) == Verdict::Unknown));

        UPDRAFT_COMPARE(*VulnRule::systemOf("Ubuntu:24.04:LTS"), std::string("Ubuntu 24.04"));
        UPDRAFT_COMPARE(*VulnRule::systemOf("AlmaLinux:9"), std::string("AlmaLinux 9."));

        for (const char* bad : { "Debian", "Debian:", "npm", "Debian:1\"3", "Ubuntu:Pro:18.04:LTS" })
        {
            REQUIRE_MESSAGE(!VulnRule::systemOf(bad), bad);
        }

        UPDRAFT_COMPARE(VulnRule::idFor(openssl()), std::string("vuln-libssl3t64-debian_13"));
        auto a = openssl();
        auto b = openssl();
        a.name = "libstdc++6";
        b.name = "libstdc__6";
        REQUIRE(VulnRule::idFor(a) != VulnRule::idFor(b));
        REQUIRE(VulnRule::idFor(a).size() <= 40);
        const std::vector<Record> one{ record(osvJson("A-1", R"({"introduced":"0"},{"fixed":"1-1"})")) };
        a = openssl();
        a.package = "libssl3t64"; // the installed package's name, which the records do not use
        REQUIRE(base::Text::contains(VulnRule::make(a, one).problem, "no record names"));
        a = openssl();
        a.ecosystem = "npm";
        REQUIRE(!VulnRule::make(a, one).ok());
        a = openssl();
        a.name = "x y";
        REQUIRE(!VulnRule::make(a, one).ok());
    }

    // Shaped as osv.dev publishes them: times to the nanosecond, members this reader has no use for, several releases
    // in one.
    void recordsAsPublished()
    {
        const std::string alma =
            R"({"id":"ALSA-2024:6783","modified":"2026-10-29T11:32:04.346138010Z","schema_version":"1.7.3","severity":[],"affected":[
            {"package":{"name":"openssl","ecosystem":"AlmaLinux:9","purl":"pkg:rpm/almalinux/openssl"},"ranges":[{"type":"ECOSYSTEM","events":[{"introduced":"0"},{"fixed":"1:3.0.7-28.el9_4"}]}]},
            {"package":{"name":"openssl-libs","ecosystem":"AlmaLinux:9"},"ranges":[{"type":"ECOSYSTEM","events":[{"introduced":"0"},{"fixed":"1:3.0.7-28.el9_4"}],"database_specific":{}}]}]})";
        const std::string ubuntu =
            R"({"id":"UBUNTU-CVE-2024-6119","modified":"2026-12-03T20:48:16.685940380Z","affected":[
            {"package":{"name":"openssl","ecosystem":"Ubuntu:22.04:LTS"},"ranges":[{"type":"ECOSYSTEM","events":[{"introduced":"0"},{"fixed":"3.0.2-0ubuntu1.18"}]}],"versions":["1.1.1l-1ubuntu1","3.0.0-1ubuntu1"],"ecosystem_specific":{"binaries":[]}},
            {"package":{"name":"openssl","ecosystem":"Ubuntu:Pro:FIPS-preview:22.04:LTS"},"ranges":[{"type":"ECOSYSTEM","events":[{"introduced":"0"}]}],"versions":["3.0.2-0ubuntu1.10+Fips1"]}]})";
        const auto a = VulnRule::make({ "AlmaLinux:9", "openssl-libs", "openssl-libs" }, { record(alma) });
        REQUIRE_MESSAGE(a.ok(), a.problem);
        const auto on =
            [](const std::string& os, const std::string& manager, const std::string& name, const std::string& v)
        {
            return Json()
                .set("os.version", os)
                .set("os.package_manager", manager)
                .set("package." + name + ".version", v);
        };

        REQUIRE((judge(a.text, on("AlmaLinux 9.4 (Seafoam Ocelot)", "dnf", "openssl-libs", "1:3.0.7-27.el9")) ==
                 Verdict::Fail));
        REQUIRE((judge(a.text, on("AlmaLinux 9.4 (Seafoam Ocelot)", "dnf", "openssl-libs", "1:3.0.7-28.el9_4")) ==
                 Verdict::Pass));
        const auto u = VulnRule::make({ "Ubuntu:22.04:LTS", "openssl", "libssl3" }, { record(ubuntu) });
        REQUIRE_MESSAGE(u.ok(), u.problem);
        REQUIRE(u.note.empty()); // Ubuntu Pro's own packages are another ecosystem
        REQUIRE((judge(u.text, on("Ubuntu 22.04.5 LTS", "apt", "libssl3", "3.0.2-0ubuntu1.9")) == Verdict::Fail));
        REQUIRE((judge(u.text, on("Ubuntu 22.04.5 LTS", "apt", "libssl3", "3.0.2-0ubuntu1.18")) == Verdict::Pass));
    }

    void recordsOfTheWrongShape()
    {
        std::string why;
        const auto refused = [&](const std::string& s)
        {
            return !Record::parse(s, &why);
        };

        REQUIRE(refused("{"));
        REQUIRE(refused(R"({"id":"a\nrule x","modified":"2026-12-01T00:00:00Z"})"));
        REQUIRE(refused(R"({"id":"A-1"})"));
        REQUIRE(refused(osvJson("A-1", R"({"introduced":"0","fixed":"1"})")));
        REQUIRE(refused(osvJson("A-1", R"({"fixed":"1"})")));
        REQUIRE(refused(osvJson("A-1", R"({"introduced":0})")));
        REQUIRE(refused(osvJson("A-1", R"({"introduced":"0"})", R"(,"versions":"1")")));
        REQUIRE(refused(osvJson("A-1", R"({"introduced":"0"})", {}, "Debian:13", "openssl", "NEW")));
        REQUIRE(refused("[" + osvJson("A-1", R"({"introduced":"0"})") + ",1]"));
    }

    // updraftctl: from downloaded files to the server, which keeps its other rules and the scripts of the replaced
    // ones.
    void fromFilesToTheServer()
    {
        test::TempDir dir;
        const std::string root = dir.path();
        const std::string data = root + "/osv";
        const std::string rules = root + "/vuln.rules";
        REQUIRE(base::Fs::makeDirs(data));
        REQUIRE(base::Fs::writeFileAtomic(data + "/DSA-1.json",
                                          osvJson("DSA-1", R"({"introduced":"0"},{"fixed":"3.5.1-1"})")));
        REQUIRE(base::Fs::writeFileAtomic(data + "/other.json", "not for us, and not even JSON"));
        const auto ctl = [&](std::vector<std::string> a)
        {
            test::Process p;
            a.insert(a.begin(), { "fleet", "rules" });
            p.start(UPDRAFTCTL_EXE, a);
            const auto done = [&]
            {
                return p.state() == test::Process::NotRunning;
            };

            test::Wait::waitFor(done, 30000);
            return std::tuple<int, std::string, std::string>(p.exitCode(), std::string(p.readAllStandardOutput()),
                                                             std::string(p.readAllStandardError()));
        };

        const auto [made, text, notes] =
            ctl({ "from-osv", data, "--ecosystem", "Debian:13", "--package", "openssl=libssl3t64" });
        REQUIRE_MESSAGE(made == 0, notes);
        REQUIRE(base::Text::contains(text, "rule vuln-libssl3t64-debian_13"));
        REQUIRE(base::Fs::writeFileAtomic(rules, text));
        UPDRAFT_COMPARE(std::get<0>(ctl({ "from-osv", data, "--ecosystem", "Debian:13", "--package", "libssl3t64" })),
                        1);
        UPDRAFT_COMPARE(
            std::get<0>(ctl({ "from-osv", root + "/all.zip", "--ecosystem", "Debian:13", "--package", "openssl" })), 1);
        UPDRAFT_COMPARE(std::get<0>(ctl({ "from-osv", data, "--package", "openssl" })), 2);

        FleetServer::Options so;
        so.adminToken = "admin";
        FleetServer server(so);
        std::string err;
        REQUIRE_MESSAGE(FleetServerTest::start(server, &err), err);
        const std::string base = "http://127.0.0.1:" + std::to_string(server.port());
        const auto api = [&](const char* method, const std::string& path, const Json& body)
        {
            return test::Fetch::run(method, base + path, "admin", body.isNull() ? std::string() : body.dump());
        };

        const std::string script = "echo one\r\n\techo \xc3\xa9\n";
        const Json fix = Json().set("interpreter", "bash").set("script", script);
        Json list = Json::Array();
        list.push(Json()
                      .set("id", "mine")
                      .set("title", "Mine")
                      .set("fact", "disk.free_gb")
                      .set("op", "ge")
                      .set("value", 5)
                      .set("fix", fix));
        list.push(Json()
                      .set("id", "vuln-libssl3t64-debian_13")
                      .set("title", "Old")
                      .set("fact", "disk.free_gb")
                      .set("op", "ge")
                      .set("value", 5)
                      .set("fix", fix));
        UPDRAFT_COMPARE(api("PUT", "/admin/rules", Json().set("rules", list)).status, 200);
        const auto [sent, said, wrong] =
            ctl({ "put", rules, "--server", base, "--token-file", ::updraft::test::tokenFile("admin") });
        REQUIRE_MESSAGE(sent == 0, wrong);
        REQUIRE(base::Text::contains(said, "0 rule(s) added, 1 replaced; the server has 2"));
        const Json now = *Json::parse(api("GET", "/admin/rules", {}).body);
        UPDRAFT_COMPARE(now["rules"][0]["fix"]["script"].asString(), script);
        UPDRAFT_COMPARE(now["rules"][1]["fix"]["script"].asString(), script);
        REQUIRE(base::Text::contains(now["rules"][1]["title"].asString(), "no vulnerability that has a fix"));
        // a machine with a package whose name has a plus is not turned away
        const Json facts = machine("3.5.0-1").set("package.libstdc++6.version", "14.2.0-19");
        Json reports = Json::Array();
        reports.push(Json().set("type", "telemetry").set("machine", "0123456789abcdef").set("facts", facts));
        const std::string report = Json().set("machine", "0123456789abcdef").set("reports", reports).dump();
        INFO(report);
        UPDRAFT_COMPARE(test::Fetch::run("POST", base + "/v1/report", "", report).status, 200);
        const Json c = *Json::parse(api("GET", "/admin/compliance", {}).body);
        INFO(c.dump());
        UPDRAFT_COMPARE(c["rules"][1]["fail"].asInt(), std::int64_t(1));
        UPDRAFT_COMPARE(std::get<0>(ctl(
        {
            "put", data + "/other.json", "--server", base, "--token-file", ::updraft::test::tokenFile("admin")
        })),
                        1);
    }
};

UPDRAFT_CASE(TstOsv, versionsInOrder)
UPDRAFT_CASE(TstOsv, theSameOrderAsDpkg)
UPDRAFT_CASE(TstOsv, rangesMeetAndMerge)
UPDRAFT_CASE(TstOsv, whatTheRuleSaysOfAMachine)
UPDRAFT_CASE(TstOsv, productsAndNames)
UPDRAFT_CASE(TstOsv, recordsAsPublished)
UPDRAFT_CASE(TstOsv, recordsOfTheWrongShape)
UPDRAFT_CASE(TstOsv, fromFilesToTheServer)
