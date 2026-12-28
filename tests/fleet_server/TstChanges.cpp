// What the server writes down as a change of a machine, and what it doesn't: a value nobody knows, load, or a source
// that was switched off.
#include "../../apps/updraft-fleet-server/FleetServer.h"
#include "../../apps/updraft-fleet-server/ForgottenMachines.h"
#include "../../apps/updraft-fleet-server/MachineChanges.h"
#include "../accounts/AccountsServer.h"
#include "ChangesBench.h"
#include "Store.h"
#include "support/Process.h"
#include "support/TempDir.h"
#include "support/TestUtil.h"
#include "updraft/base/Text.h"
#include "updraft/db/Transaction.h"
#include "updraft/fleet/ChangeWords.h"

using namespace updraft;
using base::Json;
using base::Text;
using fleet::ChangeWords;
using test::Store;

namespace
{

using Lines = std::vector<std::string>;

void expect(const ChangesBench& b, const Lines& lines)
{
    UPDRAFT_COMPARE(Text::join(b.changes(), "\n"), Text::join(lines, "\n"));
}

}

class TstChanges
{
public:
    void softwareAndNames()
    {
        for (const std::string& url : Store::urls())
        {
            ChangesBench bench(url);

            bench.state(R"({"product":"acme","installed":"1.0.0"},{"product":"later","installed":""})",
                        R"(,"label":"Lobby")");
            REQUIRE(bench.changes().empty()); // where its history begins
            bench.state(R"({"product":"acme","installed":"1.0.0"},{"product":"later","installed":""})",
                        R"(,"label":"Lobby")");
            REQUIRE(bench.changes().empty());
            bench.state(R"({"product":"acme","installed":"1.1.0"},{"product":"later","installed":"3.0.0"})",
                        R"(,"label":"Front desk")");
            expect(bench,
                   Lines({ "product.acme: 1.0.0 > 1.1.0", "product.later:  > 3.0.0", "label: Lobby > Front desk" }));
            bench.state(R"({"product":"acme","installed":""})", R"(,"label":"Front desk")");
            UPDRAFT_COMPARE(bench.changes().size(), std::size_t(5));
            UPDRAFT_COMPARE(bench.changes()[3], std::string("product.acme: 1.1.0 > "));
            UPDRAFT_COMPARE(bench.changes()[4], std::string("product.later: 3.0.0 > "));

            // it says no name any more: what it was called goes, the rest stays
            bench.state("", "");
            UPDRAFT_COMPARE(bench.changes().size(), std::size_t(4));
            bench.state("", R"(,"label":"Lab")");
            UPDRAFT_COMPARE(bench.changes().size(), std::size_t(4));
        }
    }

    void whatWasPutBack()
    {
        for (const std::string& url : Store::urls())
        {
            ChangesBench bench(url);

            const auto system = [&](const std::string& at, const std::string& states, const std::string& events = "")
            {
                bench.send(*Json::parse(R"({"type":"system","machine":")" + Store::kMachine + R"(","report":{"at":")" +
                                        at + R"(","states":{)" + states + R"(},"events":[)" + events + "]}}"));
            };

            const std::string good = R"("firewall":{"state":"in-place"})";
            const std::string back = R"({"id":"firewall","what":"put-back"})";

            system("1", good);
            REQUIRE(bench.changes().empty());
            system("2", good, back);
            system("2", good, back);                                         // the same report once more
            system("3", R"("firewall":{"state":"unknown","why":"failed"})"); // nobody knows: no change
            system("4", R"("firewall":{"state":"failed","why":"failed"},"file:motd":{"state":"in-place"})");
            expect(bench, Lines(
            {
                "kept.firewall:  > put-back", "kept.file:motd:  > in-place", "kept.firewall: in-place > failed"
            }));
            UPDRAFT_COMPARE(ChangeWords::name("kept.file:motd"), std::string("File motd"));
            UPDRAFT_COMPARE(ChangeWords::text("kept.firewall", "", "put-back"),
                            std::string("Changed by something else, and put back"));
            UPDRAFT_COMPARE(ChangeWords::text("kept.firewall", "in-place", "failed"),
                            std::string("In place to Could not be set"));
            bench.send(Json().set("type", "system").set("machine", Store::kMachine));
            REQUIRE(bench.changes().empty());
        }
    }

    void whatTheComputerIs()
    {
        for (const std::string& url : Store::urls())
        {
            ChangesBench bench(url);

            const auto computer = [&](const std::string& c)
            {
                bench.state("", R"(,"computer":)" + c);
            };

            computer(
                R"({"maker":"Dell","model":"OptiPlex 7010","serial":"A1","system":"Debian 12","user":"kim","addresses":["10.0.0.7","10.0.0.8"]})");
            computer(
                // no model and no address: it doesn't know them
                R"({"maker":"Dell","serial":"A1","system":"Debian 13","user":"lee","addresses":[]})");
            expect(bench, Lines({ "computer.system: Debian 12 > Debian 13" }));
            computer(
                R"({"maker":"Dell","model":"OptiPlex 7010","serial":"A1","system":"Debian 13","addresses":["10.0.0.8","10.0.0.9"]})");
            expect(bench, Lines(
            {
                "computer.system: Debian 12 > Debian 13", "address.10.0.0.9:  > 10.0.0.9",
                "address.10.0.0.7: 10.0.0.7 > "
            }));
            bench.state(""); // report.details is off
            REQUIRE(bench.changes().empty());
        }
    }

    void factsThatCount()
    {
        for (const std::string& url : Store::urls())
        {
            ChangesBench bench(url);

            bench.facts(
                R"({"os.version":"macOS 27.1","disk.free_gb":100,"cpu.percent":3,"memory.total_gb":15.5,"agent.uptime_s":5,"security.firewall":"on","security.sip":"unknown","security.sip.reason":"timeout","package.curl.state":"absent"})");
            bench.facts(
                R"({"os.version":"macOS 27.2","disk.free_gb":50,"cpu.percent":90,"memory.total_gb":15.6,"agent.uptime_s":9,"security.firewall":"unknown","security.firewall.reason":"failed","security.sip":"on","package.curl.state":"installed","package.curl.version":"8.1"})");
            expect(bench, Lines({ "os.version: macOS 27.1 > macOS 27.2", "package.curl:  > 8.1" }));
            bench.facts(
                R"({"os.version":"macOS 27.2","memory.total_gb":32,"security.firewall":"off","security.sip":"on","package.curl.state":"unknown"})");
            UPDRAFT_COMPARE(bench.changes().size(), std::size_t(4));
            UPDRAFT_COMPARE(bench.changes()[2], std::string("memory.total_gb: 15.5 GB > 32.0 GB"));
            UPDRAFT_COMPARE(bench.changes()[3],
                            std::string("security.firewall: on > off")); // what was unknown in between is not lost
            bench.state("", R"-(,"computer":{"system":"macOS 27.2 (26B1)"})-");
            bench.state("", R"-(,"computer":{"system":"macOS 27.3 (26C1)"})-");
            UPDRAFT_COMPARE(bench.changes().size(), std::size_t(4)); // the system counts once, as the facts say it
            bench.facts(R"({"os.version":"macOS 27.2","package.curl.state":"absent"})"); // report.posture is off
            expect(bench, Lines(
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
            ChangesBench bench(url);
            const std::string text = R"("model":"SSD A","size_gb":500,"health":"good"})";
            const std::string otherText = R"("model":"Disk C","size_gb":4000,"health":)";

            bench.disks(R"({"name":"sda",)" + text + R"(,{"name":"sdb",)" + otherText + R"("good"})");
            bench.disks(R"({"name":"sdb",)" + text + R"(,{"name":"sda",)" + otherText +
                        R"("unknown","reason":"asleep"})"); // other letters after a restart
            REQUIRE(bench.changes().empty());
            bench.disks("");
            bench.disks(R"({"name":"sda",)" + text + R"(,{"name":"sdb",)" + otherText + R"("good"})");
            bench.disks(R"({"name":"sda",)" + text + R"(,{"name":"sdb",)" + otherText + R"("failing"})");
            bench.disks(
                // nothing could be read: nothing is gone
                R"({"name":"sda","size_gb":0,"health":"unknown","reason":"timeout"})");
            bench.disks(R"({"name":"sda",)" + text);
            expect(bench, Lines({ "disk.Disk C, 4000 GB: good > failing", "disk.Disk C, 4000 GB: failing > " }));
            bench.disks("");
        }
    }

    void administratorsComeAndGo()
    {
        for (const std::string& url : Store::urls())
        {
            ChangesBench bench(url);

            const auto say = [&](const std::string& list, const std::string& rest = {})
            {
                const auto parsed = Json::parse(R"({"accounts":[)" + list + "]" + rest + "}");

                REQUIRE(parsed);
                bench.send(Json().set("type", "accounts").set("machine", Store::kMachine).set("report", *parsed));
            };

            const std::string anna = R"({"name":"anna","enabled":"yes","admin":"yes"})";
            const std::string bob = R"({"name":"bob","enabled":"yes","admin":)";

            bench.state("");
            say(anna + "," + bob + R"("no"})");
            say(anna + "," + bob + R"("yes"})");
            say(anna + "," + bob + R"("unknown"})"); // neither gone nor new
            say("", R"(,"reason":"permission")");
            say(anna + "," + bob + R"("no"})");
            expect(bench, Lines({ "admin.bob:  > yes", "admin.bob: yes > " }));

            const auto machine = [&]
            {
                return s_machine(bench);
            };

            UPDRAFT_COMPARE(machine()["facts"]["accounts.admins"].asNumber(), 1.0);
            UPDRAFT_COMPARE(machine()["accounts"]["accounts"].size(), std::size_t(2));
            bench.send(Json().set("type", "accounts").set("machine", Store::kMachine)); // switched off: it is all gone
            REQUIRE(machine()["accounts"].isNull());
            REQUIRE(bench.changes().empty());
        }
    }

    static Json s_machine(const ChangesBench& b) { return b.s.machines->machine(Store::kMachine, b.s.now); }

    void systemPackagesFromTheCatalogue()
    {
        for (const std::string& url : Store::urls())
        {
            ChangesBench bench(url);

            const auto software = [&](const std::string& version)
            {
                bench.send(*Json::parse(
                    R"({"type":"software","machine":")" + Store::kMachine +
                    R"(","catalog":1,"manager":"apt","packages":[{"id":"editor","kind":"system","version":")" +
                    version + R"(","by":"person"}]})"));
            };

            software("1");
            software("2");
            expect(bench, Lines({ "software.editor: 1 > 2" }));
            bench.facts(R"({"os.version":"Debian 12","package.nano.state":"installed","package.nano.version":"2"})");
            software("3");
            expect(bench, Lines({ "software.editor: 1 > 2" })); // the facts say it, once
        }
    }

    void nothingGrowsWithoutEnd()
    {
        for (const std::string& url : Store::urls())
        {
            ChangesBench bench(url);
            db::Transaction tx(*bench.s.db);

            for (int i = 0; i < int(MachineChanges::kMostPerMachine) + 50; ++i)
            {
                bench.state(R"({"product":"acme","installed":"1.0.)" + std::to_string(i) + R"("})", {},
                            i < 100 ? 401 : 3);
            }

            tx.commit();

            const auto count = [&]
            {
                return bench.s.db->queryRow("SELECT COUNT(*) FROM machine_changes")->integer(0);
            };

            UPDRAFT_COMPARE(count(), MachineChanges::kMostPerMachine);
            REQUIRE(bench.s.retention->policy().removesAnything());

            while (bench.s.retention->step(bench.s.now))
            {
            }

            UPDRAFT_COMPARE(bench.s.retention->counts().changes, std::int64_t(50));
            UPDRAFT_COMPARE(count(), MachineChanges::kMostPerMachine - 50);
            REQUIRE(ForgottenMachines(*bench.s.db).forget(Store::kMachine, bench.s.now));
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
        test::AccountsServer server(dir.filePath("fleet.sqlite"));

        server.start();
        server.add("vera", accounts::Role::Viewer);

        const std::string vera = server.token("vera");

        const auto report = [&](const std::string& machine, const std::string& version)
        {
            Json array = Json::Array{ Json().set("product", "acme").set("installed", version) };

            UPDRAFT_COMPARE(server
                                .call("POST", "/v1/report", "",
                                      Json().set("reports", Json::Array
                                      {
                                          Json()
                                              .set("type", "state")
                                              .set("machine", machine)
                                              .set("platform", "x")
                                              .set("agent", "1.0.0")
                                              .set("label", "=Lobby")
                                              .set("products", std::move(array))
                                      }))
                                .status,
                            200);
        };

        for (const char* v : { "1.0.0", "1.1.0", "1.2.0" })
        {
            report(Store::kMachine, v);
            report(Store::kOther, v);
        }

        const auto all = server.call("GET", "/admin/changes", vera).body;

        UPDRAFT_COMPARE(all["changes"].size(), std::size_t(4));
        UPDRAFT_COMPARE(all["kept_days"].asInt(), std::int64_t(400));

        const auto page = server.call("GET", "/admin/changes?limit=1&machine=" + Store::kMachine, vera).body;

        REQUIRE((page["changes"].size() == 1 && page["more"].asBool() &&
                 page["changes"][0]["after"].asString() == "1.2.0"));

        const auto rest = server
                              .call("GET",
                                    "/admin/changes?machine=" + Store::kMachine +
                                        "&before=" + std::to_string(page["changes"][0]["id"].asInt()),
                                    vera)
                              .body;

        REQUIRE((rest["changes"].size() == 1 && !rest["more"].asBool() &&
                 rest["changes"][0]["before"].asString() == "1.0.0"));

        for (const char* bad : { "?limit=0", "?limit=1001", "?before=x", "?machine=%27" })
        {
            UPDRAFT_COMPARE(server.call("GET", std::string("/admin/changes") + bad, vera).status, 400);
        }

        const auto ctl = [&](std::vector<std::string> args)
        {
            args.insert(args.begin(),
            {
                "fleet", "changes", "--server", server.base(), "--token-file", ::updraft::test::tokenFile(vera)
            });

            test::Process process;

            process.start(UPDRAFTCTL_EXE, args);
            REQUIRE(process.waitForFinished(60000));
            return std::pair(process.exitCode(), process.readAllStandardOutput() + process.readAllStandardError());
        };

        REQUIRE(Text::contains(ctl({ "--machine", Store::kMachine }).second, "=Lobby  acme: 1.1.0 to 1.2.0"));

        const std::string csv = ctl({ "--csv", "--limit", "3" }).second;

        UPDRAFT_COMPARE(std::ranges::count(csv, '\n'), std::ptrdiff_t(4));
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
