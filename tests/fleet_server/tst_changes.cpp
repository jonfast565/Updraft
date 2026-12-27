// What the server writes down as a change of a machine, and what it doesn't: a value nobody knows, load, or a source that was switched off.
#include "TestUtil.h"
#include "../accounts/AccountsServer.h"
#include "FleetServer.h"
#include "ForgottenMachines.h"
#include "MachineChanges.h"
#include "StoreFixture.h"

#include "updraft/base/Text.h"
#include "updraft/fleet/ChangeWords.h"

#include "ChildProcess.h"
#include "Files.h"

#include <algorithm>

using namespace updraft;
using base::Json;
using base::Text;
using fleet::ChangeWords;
using test::Store;

namespace
{

struct Bench
{
    Store s;

    explicit Bench(const std::string& url)
        : s(url)
    {}

    void send(Json entry, int days = 0) const { s.report(std::move(entry), days); }

    void state(const std::string& products, const std::string& rest = {}, int days = 0) const
    {
        const auto j =
            Json::parse(R"({"type":"state","machine":")" + Store::kMachine +
                        R"(","platform":"linux-x86_64","agent":"1.0.0","products":[)" + products + "]" + rest + "}");
        REQUIRE(j);
        send(*j, days);
    }

    void facts(const std::string& facts) const
    {
        const auto j = Json::parse(facts);
        REQUIRE(j);
        send(Json()
                 .set("type", "telemetry")
                 .set("machine", Store::kMachine)
                 .set("agent", "1.0.0")
                 .set("check_interval_minutes", 60)
                 .set("facts", *j));
    }

    void disks(const std::string& list) const
    {
        const auto j = list.empty() ? std::optional(Json()) : Json::parse(R"({"volumes":[],"disks":[)" + list + "]}");
        REQUIRE(j);
        send(Json().set("type", "disks").set("machine", Store::kMachine).set("report", *j));
    }

    // "item: before > after" of each, the oldest first; what was asked for is written down once
    std::vector<std::string> changes(const std::string& machine = Store::kMachine) const
    {
        bool more = false;
        std::vector<std::string> out;

        const Json list = MachineChanges(*s.db).list(machine, 0, 1000, &more);
        for (const Json& c : list.array())
        {
            out.insert(out.begin(),
                       c["item"].asString() + ": " + c["before"].asString() + " > " + c["after"].asString());
        }

        return out;
    }
};

using Lines = std::vector<std::string>;

void expect(const Bench& b, const Lines& lines)
{
    UPDRAFT_COMPARE(Text::join(b.changes(), "\n"), Text::join(lines, "\n"));
}

} // namespace

class TstChanges
{
public:
    void softwareAndNames()
    {
        for (const std::string& url : Store::urls())
        {
            Bench b(url);
            b.state(R"({"product":"acme","installed":"1.0.0"},{"product":"later","installed":""})",
                    R"(,"label":"Lobby")");
            REQUIRE(b.changes().empty()); // where its history begins
            b.state(R"({"product":"acme","installed":"1.0.0"},{"product":"later","installed":""})",
                    R"(,"label":"Lobby")");
            REQUIRE(b.changes().empty());
            b.state(R"({"product":"acme","installed":"1.1.0"},{"product":"later","installed":"3.0.0"})",
                    R"(,"label":"Front desk")");
            expect(b, Lines({ "product.acme: 1.0.0 > 1.1.0", "product.later:  > 3.0.0", "label: Lobby > Front desk" }));
            b.state(R"({"product":"acme","installed":""})", R"(,"label":"Front desk")");
            UPDRAFT_COMPARE(b.changes().size(), std::size_t(5));
            UPDRAFT_COMPARE(b.changes()[3], std::string("product.acme: 1.1.0 > "));
            UPDRAFT_COMPARE(b.changes()[4], std::string("product.later: 3.0.0 > "));
            // it says no name any more: what it was called goes, the rest stays
            b.state("", "");
            UPDRAFT_COMPARE(b.changes().size(), std::size_t(4));
            b.state("", R"(,"label":"Lab")");
            UPDRAFT_COMPARE(b.changes().size(), std::size_t(4));
        }
    }

    void whatWasPutBack()
    {
        for (const std::string& url : Store::urls())
        {
            Bench b(url);
            const auto system = [&](const std::string& at, const std::string& states, const std::string& events = "")
            {
                b.send(*Json::parse(R"({"type":"system","machine":")" + Store::kMachine + R"(","report":{"at":")" + at +
                                    R"(","states":{)" + states + R"(},"events":[)" + events + "]}}"));
            };

            const std::string good = R"("firewall":{"state":"in-place"})",
                              back = R"({"id":"firewall","what":"put-back"})";
            system("1", good);
            REQUIRE(b.changes().empty());
            system("2", good, back);
            system("2", good, back);                                         // the same report once more
            system("3", R"("firewall":{"state":"unknown","why":"failed"})"); // nobody knows: no change
            system("4", R"("firewall":{"state":"failed","why":"failed"},"file:motd":{"state":"in-place"})");
            expect(b, Lines(
            {
                "kept.firewall:  > put-back", "kept.file:motd:  > in-place", "kept.firewall: in-place > failed"
            }));
            UPDRAFT_COMPARE(ChangeWords::name("kept.file:motd"), std::string("File motd"));
            UPDRAFT_COMPARE(ChangeWords::text("kept.firewall", "", "put-back"),
                            std::string("Changed by something else, and put back"));
            UPDRAFT_COMPARE(ChangeWords::text("kept.firewall", "in-place", "failed"),
                            std::string("In place to Could not be set"));
            b.send(Json().set("type", "system").set("machine", Store::kMachine));
            REQUIRE(b.changes().empty());
        }
    }

    void whatTheComputerIs()
    {
        for (const std::string& url : Store::urls())
        {
            Bench b(url);
            const auto computer = [&](const std::string& c)
            {
                b.state("", R"(,"computer":)" + c);
            };

            computer(
                R"({"maker":"Dell","model":"OptiPlex 7010","serial":"A1","system":"Debian 12","user":"kim","addresses":["10.0.0.7","10.0.0.8"]})");
            computer(
                R"({"maker":"Dell","serial":"A1","system":"Debian 13","user":"lee","addresses":[]})"); // no model and no address: it doesn't know them
            expect(b, Lines({ "computer.system: Debian 12 > Debian 13" }));
            computer(
                R"({"maker":"Dell","model":"OptiPlex 7010","serial":"A1","system":"Debian 13","addresses":["10.0.0.8","10.0.0.9"]})");
            expect(b, Lines(
            {
                "computer.system: Debian 12 > Debian 13", "address.10.0.0.9:  > 10.0.0.9",
                "address.10.0.0.7: 10.0.0.7 > "
            }));
            b.state(""); // report.details is off
            REQUIRE(b.changes().empty());
        }
    }

    void factsThatCount()
    {
        for (const std::string& url : Store::urls())
        {
            Bench b(url);
            b.facts(
                R"({"os.version":"macOS 27.1","disk.free_gb":100,"cpu.percent":3,"memory.total_gb":15.5,"agent.uptime_s":5,"security.firewall":"on","security.sip":"unknown","security.sip.reason":"timeout","package.curl.state":"absent"})");
            b.facts(
                R"({"os.version":"macOS 27.2","disk.free_gb":50,"cpu.percent":90,"memory.total_gb":15.6,"agent.uptime_s":9,"security.firewall":"unknown","security.firewall.reason":"failed","security.sip":"on","package.curl.state":"installed","package.curl.version":"8.1"})");
            expect(b, Lines({ "os.version: macOS 27.1 > macOS 27.2", "package.curl:  > 8.1" }));
            b.facts(
                R"({"os.version":"macOS 27.2","memory.total_gb":32,"security.firewall":"off","security.sip":"on","package.curl.state":"unknown"})");
            UPDRAFT_COMPARE(b.changes().size(), std::size_t(4));
            UPDRAFT_COMPARE(b.changes()[2], std::string("memory.total_gb: 15.5 GB > 32.0 GB"));
            UPDRAFT_COMPARE(b.changes()[3],
                            std::string("security.firewall: on > off")); // what was unknown in between is not lost
            b.state("", R"-(,"computer":{"system":"macOS 27.2 (26B1)"})-");
            b.state("", R"-(,"computer":{"system":"macOS 27.3 (26C1)"})-");
            UPDRAFT_COMPARE(b.changes().size(), std::size_t(4)); // the system counts once, as the facts say it
            b.facts(R"({"os.version":"macOS 27.2","package.curl.state":"absent"})"); // report.posture is off
            expect(b, Lines(
            {
                "os.version: macOS 27.1 > macOS 27.2", "package.curl:  > 8.1", "memory.total_gb: 15.5 GB > 32.0 GB",
                "package.curl: 8.1 > "
            }));
        }
    }

    void disksComeGoAndFail()
    {
        for (const std::string& url : Store::urls())
        {
            Bench b(url);
            const std::string a = R"("model":"SSD A","size_gb":500,"health":"good"})",
                              c = R"("model":"Disk C","size_gb":4000,"health":)";
            b.disks(R"({"name":"sda",)" + a + R"(,{"name":"sdb",)" + c + R"("good"})");
            b.disks(R"({"name":"sdb",)" + a + R"(,{"name":"sda",)" + c +
                    R"("unknown","reason":"asleep"})"); // other letters after a restart
            REQUIRE(b.changes().empty());
            b.disks("");
            b.disks(R"({"name":"sda",)" + a + R"(,{"name":"sdb",)" + c + R"("good"})");
            b.disks(R"({"name":"sda",)" + a + R"(,{"name":"sdb",)" + c + R"("failing"})");
            b.disks(
                R"({"name":"sda","size_gb":0,"health":"unknown","reason":"timeout"})"); // nothing could be read: nothing is gone
            b.disks(R"({"name":"sda",)" + a);
            expect(b, Lines({ "disk.Disk C, 4000 GB: good > failing", "disk.Disk C, 4000 GB: failing > " }));
            b.disks("");
        }
    }

    void administratorsComeAndGo()
    {
        for (const std::string& url : Store::urls())
        {
            Bench b(url);
            const auto say = [&](const std::string& list, const std::string& rest = {})
            {
                const auto j = Json::parse(R"({"accounts":[)" + list + "]" + rest + "}");
                REQUIRE(j);
                b.send(Json().set("type", "accounts").set("machine", Store::kMachine).set("report", *j));
            };

            const std::string anna = R"({"name":"anna","enabled":"yes","admin":"yes"})",
                              bob = R"({"name":"bob","enabled":"yes","admin":)";
            b.state("");
            say(anna + "," + bob + R"("no"})");
            say(anna + "," + bob + R"("yes"})");
            say(anna + "," + bob + R"("unknown"})"); // neither gone nor new
            say("", R"(,"reason":"permission")");
            say(anna + "," + bob + R"("no"})");
            expect(b, Lines({ "admin.bob:  > yes", "admin.bob: yes > " }));
            const auto machine = [&]
            {
                return s_machine(b);
            };

            UPDRAFT_COMPARE(machine()["facts"]["accounts.admins"].asNumber(), 1.0);
            UPDRAFT_COMPARE(machine()["accounts"]["accounts"].size(), std::size_t(2));
            b.send(Json().set("type", "accounts").set("machine", Store::kMachine)); // switched off: it is all gone
            REQUIRE(machine()["accounts"].isNull());
            REQUIRE(b.changes().empty());
        }
    }

    static Json s_machine(const Bench& b) { return b.s.machines->machine(Store::kMachine, b.s.now); }

    void systemPackagesFromTheCatalogue()
    {
        for (const std::string& url : Store::urls())
        {
            Bench b(url);
            const auto software = [&](const std::string& version)
            {
                b.send(*Json::parse(
                    R"({"type":"software","machine":")" + Store::kMachine +
                    R"(","catalog":1,"manager":"apt","packages":[{"id":"editor","kind":"system","version":")" +
                    version + R"(","by":"person"}]})"));
            };

            software("1");
            software("2");
            expect(b, Lines({ "software.editor: 1 > 2" }));
            b.facts(R"({"os.version":"Debian 12","package.nano.state":"installed","package.nano.version":"2"})");
            software("3");
            expect(b, Lines({ "software.editor: 1 > 2" })); // the facts say it, once
        }
    }

    void nothingGrowsWithoutEnd()
    {
        for (const std::string& url : Store::urls())
        {
            Bench b(url);
            db::Transaction tx(*b.s.db);

            for (int i = 0; i < int(MachineChanges::kMostPerMachine) + 50; ++i)
            {
                b.state(R"({"product":"acme","installed":"1.0.)" + std::to_string(i) + R"("})", {}, i < 100 ? 401 : 3);
            }

            tx.commit();
            const auto count = [&]
            {
                return b.s.db->queryRow("SELECT COUNT(*) FROM machine_changes")->integer(0);
            };

            UPDRAFT_COMPARE(count(), MachineChanges::kMostPerMachine);
            REQUIRE(b.s.retention->policy().removesAnything());

            while (b.s.retention->step(b.s.now))
            {
            }

            UPDRAFT_COMPARE(b.s.retention->counts().changes, std::int64_t(50));
            UPDRAFT_COMPARE(count(), MachineChanges::kMostPerMachine - 50);
            REQUIRE(ForgottenMachines(*b.s.db).forget(Store::kMachine, b.s.now));
            UPDRAFT_COMPARE(count(), std::int64_t(0));
        }
    }

    void inWords()
    {
        UPDRAFT_COMPARE(ChangeWords::name("product.acme"), std::string("acme"));
        UPDRAFT_COMPARE(ChangeWords::text("product.acme", "1.0", "1.1"), std::string("1.0 to 1.1"));
        UPDRAFT_COMPARE(ChangeWords::text("product.acme", "1.0", ""), std::string("Removed, was 1.0"));
        UPDRAFT_COMPARE(ChangeWords::name("address.10.0.0.7"), std::string("Address"));
        UPDRAFT_COMPARE(ChangeWords::text("address.10.0.0.7", "", "10.0.0.7"), std::string("Added: 10.0.0.7"));
        UPDRAFT_COMPARE(ChangeWords::text("address.10.0.0.7", "10.0.0.7", ""), std::string("Removed: 10.0.0.7"));
        UPDRAFT_COMPARE(ChangeWords::name("security.firewall"), std::string("Firewall"));
        UPDRAFT_COMPARE(ChangeWords::text("security.firewall", "on", "off"), std::string("On to Off"));
        UPDRAFT_COMPARE(ChangeWords::text("disk.SSD A, 500 GB", "good", "failing"),
                        std::string("SSD A, 500 GB: failing"));
        UPDRAFT_COMPARE(ChangeWords::text("disk.SSD A, 500 GB", "good", ""), std::string("Removed: SSD A, 500 GB"));
        UPDRAFT_COMPARE(ChangeWords::name("something"), std::string("something")); // from a newer server
    }

    void overTheApiAndTheCommandLine()
    {
        test::TempDir dir;
        test::AccountsServer s(dir.filePath("fleet.sqlite"));
        s.start();
        s.add("vera", accounts::Role::Viewer);
        const std::string vera = s.token("vera");
        const auto report = [&](const std::string& machine, const std::string& version)
        {
            Json p = Json::Array{ Json().set("product", "acme").set("installed", version) };
            UPDRAFT_COMPARE(s.call("POST", "/v1/report", "",
                                   Json().set("reports", Json::Array
                                   {
                                       Json()
                                           .set("type", "state")
                                           .set("machine", machine)
                                           .set("platform", "x")
                                           .set("agent", "1.0.0")
                                           .set("label", "=Lobby")
                                           .set("products", std::move(p))
                                   }))
                                .status,
                            200);
        };

        for (const char* v : { "1.0.0", "1.1.0", "1.2.0" })
        {
            report(Store::kMachine, v);
            report(Store::kOther, v);
        }

        const auto all = s.call("GET", "/admin/changes", vera).body;
        UPDRAFT_COMPARE(all["changes"].size(), std::size_t(4));
        UPDRAFT_COMPARE(all["kept_days"].asInt(), std::int64_t(400));
        const auto page = s.call("GET", "/admin/changes?limit=1&machine=" + Store::kMachine, vera).body;
        REQUIRE((page["changes"].size() == 1 && page["more"].asBool() &&
                 page["changes"][0]["after"].asString() == "1.2.0"));
        const auto rest = s.call("GET",
                                 "/admin/changes?machine=" + Store::kMachine +
                                     "&before=" + std::to_string(page["changes"][0]["id"].asInt()),
                                 vera)
                              .body;
        REQUIRE((rest["changes"].size() == 1 && !rest["more"].asBool() &&
                 rest["changes"][0]["before"].asString() == "1.0.0"));

        for (const char* bad : { "?limit=0", "?limit=1001", "?before=x", "?machine=%27" })
        {
            UPDRAFT_COMPARE(s.call("GET", std::string("/admin/changes") + bad, vera).status, 400);
        }

        const auto ctl = [&](std::vector<std::string> args)
        {
            args.insert(args.begin(),
                        { "fleet", "changes", "--server", s.base(), "--token-file", ::updraft::test::tokenFile(vera) });
            test::Process p;
            p.start(UPDRAFTCTL_EXE, args);
            REQUIRE(p.waitForFinished(60000));
            return std::pair(p.exitCode(), p.readAllStandardOutput() + p.readAllStandardError());
        };

        REQUIRE(Text::contains(ctl({ "--machine", Store::kMachine }).second, "=Lobby  acme: 1.1.0 to 1.2.0"));
        const std::string csv = ctl({ "--csv", "--limit", "3" }).second;
        UPDRAFT_COMPARE(std::count(csv.begin(), csv.end(), '\n'), std::ptrdiff_t(4));
        REQUIRE(!Text::contains(csv, "\"=Lobby\"")); // never a formula
        UPDRAFT_COMPARE(ctl({ "--limit", "0" }).first, 2);
    }
};

UPDRAFT_CASE(TstChanges, softwareAndNames)
UPDRAFT_CASE(TstChanges, whatTheComputerIs)
UPDRAFT_CASE(TstChanges, factsThatCount)
UPDRAFT_CASE(TstChanges, disksComeGoAndFail)
UPDRAFT_CASE(TstChanges, administratorsComeAndGo)
UPDRAFT_CASE(TstChanges, systemPackagesFromTheCatalogue)
UPDRAFT_CASE(TstChanges, nothingGrowsWithoutEnd)
UPDRAFT_CASE(TstChanges, inWords)
UPDRAFT_CASE(TstChanges, overTheApiAndTheCommandLine)
UPDRAFT_CASE(TstChanges, whatWasPutBack)
