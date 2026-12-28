// Requests for help from people at the machines: what is stored and what isn't, who may take and close them, what goes
// back to the machine, and that an alert about one names no word of its note.
#include "../../apps/updraft-fleet-server/AdminTermStore.h"
#include "../../apps/updraft-fleet-server/AlertDesk.h"
#include "../../apps/updraft-fleet-server/HelpDesk.h"
#include "../../apps/updraft-fleet-server/HelpStore.h"
#include "../../apps/updraft-fleet-server/MachineChanges.h"
#include "../accounts/AccountsServer.h"
#include "Store.h"
#include "support/Bytes.h"
#include "support/DeadlineTimer.h"
#include "support/ElapsedTimer.h"
#include "support/Env.h"
#include "support/Log.h"
#include "support/MailSink.h"
#include "support/Process.h"
#include "support/Random.h"
#include "support/Regex.h"
#include "support/RegexMatch.h"
#include "support/RegexMatchIterator.h"
#include "support/Sys.h"
#include "support/TempDir.h"
#include "support/TestUtil.h"
#include "support/Uuid.h"

using namespace updraft;
using base::Json;
using base::Text;
using base::Time;
using test::Store;

namespace
{

std::string idOf(int n)
{
    std::string text = std::to_string(n);

    return std::string(16 - text.size(), '0') + text;
}

HelpRequest request(int n, const std::string& note = "It beeps")
{
    return { idOf(n), "2026-12-21T11:59:00Z", "device", note, {} };
}

Json entry(const std::string& machine, const HelpRequest& r)
{
    return Json().set("type", "help_request").set("machine", machine).set("request", r.toJson());
}

Json terms(const std::string& machine, const std::vector<AdminTerm>& all)
{
    Json list
    {
        Json::Array{}
    };

    for (const AdminTerm& t : all)
    {
        list.push(t.toJson());
    }

    return Json().set("type", "admin_terms").set("machine", machine).set("terms", std::move(list));
}

AdminTerm term(int n)
{
    return
    {
        idOf(n),
        "anna",
        "2026-12-21T11:59:00Z",
        "2026-12-21T12:59:00Z",
        60,
        "ahead",
        {},
        "a printer",
        AdminTerm::State::Running,
        {},
        {},
        {},
        {}
    };
}

}

class TstHelp
{
public:
    void whatIsStoredAndHowMany()
    {
        for (const std::string& url : Store::urls())
        {
            Store store(url);
            const HelpStore help(*store.db);

            REQUIRE(help.createTables());

            const auto report = [&](const Json& e, base::TimePoint at)
            {
                return store.reports->store(Json(Json::Array{ e }), at);
            };

            for (int i = 1; i <= 5; ++i)
            {
                UPDRAFT_COMPARE(report(entry(Store::kMachine, request(i)), store.now), 1);
            }

            UPDRAFT_COMPARE(report(entry(Store::kMachine, request(5)), store.now),
                            1); // its answer was lost: taken, not doubled
            UPDRAFT_COMPARE(help.list(true).size(), std::size_t(5));
            UPDRAFT_COMPARE(report(entry(Store::kMachine, request(6)), store.now), 0); // the sixth of a day
            UPDRAFT_COMPARE(report(entry(Store::kOther, request(6)), store.now), 1);   // of another machine
            UPDRAFT_COMPARE(report(entry(Store::kMachine, request(6)), store.now + std::chrono::hours(25)), 1);

            HelpRequest bad = request(7);
            bad.subject = "nonsense";

            UPDRAFT_COMPARE(report(entry(Store::kOther, bad), store.now), 0);
            UPDRAFT_COMPARE(report(entry(Store::kOther, request(7, std::string(1001, 'x'))), store.now), 0);
            UPDRAFT_COMPARE(report(entry("not a machine", request(7)), store.now), 0);

            std::string machine;
            const std::string now = Time::toIso(store.now);
            const std::int64_t first = help.list(true).back().number;

            REQUIRE(help.move(first, HelpState::State::Taken, "oscar", now, &machine) == HelpStore::Moved::Done);
            UPDRAFT_COMPARE(machine, Store::kMachine);
            REQUIRE(help.move(first, HelpState::State::Taken, "oscar", now, &machine) == HelpStore::Moved::Already);
            REQUIRE(help.move(first, HelpState::State::Taken, "alice", now, &machine) ==
                    HelpStore::Moved::Done); // somebody else goes on with it
            REQUIRE(help.move(first, HelpState::State::Closed, "alice", now, &machine) == HelpStore::Moved::Done);
            REQUIRE(help.move(first, HelpState::State::Taken, "oscar", now, &machine) ==
                    HelpStore::Moved::Already); // closed stays closed
            REQUIRE(help.move(999999, HelpState::State::Taken, "oscar", now, &machine) == HelpStore::Moved::Unknown);
            UPDRAFT_COMPARE(help.list(false).size(), std::size_t(6));
            UPDRAFT_COMPARE(help.waiting().size(), std::size_t(6));

            const auto states = HelpState::read(help.states(Store::kMachine));

            REQUIRE((states && states->size() == 6 && states->back().id == idOf(1) &&
                     states->back().state == HelpState::State::Closed));
            UPDRAFT_COMPARE(help.states(Store::kOther).size(), std::size_t(1)); // each machine hears of its own
        }
    }

    void theyGoWithTime()
    {
        for (const std::string& url : Store::urls())
        {
            RetentionPolicy ten;
            ten.helpDays = 10;
            Store store(url, ten);

            REQUIRE(HelpStore(*store.db).createTables());

            const auto at = [&](int n, int days)
            {
                UPDRAFT_COMPARE(
                    store.reports->store(Json(Json::Array{ entry(Store::kMachine, request(n)) }), store.daysAgo(days)),
                    1);
            };

            at(1, 30);
            at(2, 3);

            while (store.retention->step(store.now))
            {
            }

            const auto left = HelpStore(*store.db).list(true);

            REQUIRE((left.size() == 1 && left[0].request.id == idOf(2)));
        }
    }

    // Who may do what, what comes back to the machine, and what the command line shows.
    void theApi()
    {
        test::TempDir dir;
        test::AccountsServer server(dir.filePath("fleet.sqlite"));

        server.start();
        server.add("alice", accounts::Role::Admin);
        server.add("oscar", accounts::Role::Operator);
        server.add("vera", accounts::Role::Viewer);

        const std::string oscar = server.token("oscar");
        const std::string vera = server.token("vera");

        const auto report = [&](const std::string& seen, Json reports)
        {
            return server.call("POST", "/v1/report", "",
                               Json()
                                   .set("machine", Store::kMachine)
                                   .set("host_groups", Json::Array{})
                                   .set("help_seen", seen)
                                   .set("reports", std::move(reports)));
        };

        HelpRequest answer = request(1, "Paper jam\n\x1b[31mred");
        answer.problems = { HelpRequest::problemLine("2026-12-21T11:00:00Z", "Acme: could not install") };

        REQUIRE(!answer.problem().empty()); // a control character is refused, not cleaned
        answer.note = "Paper jam\nsecond line";
        REQUIRE_MESSAGE(answer.problem().empty(), answer.problem());

        const auto sent = report("", Json::Array{ entry(Store::kMachine, answer) });

        REQUIRE_MESSAGE((sent.status == 200 && sent.body["accepted"].asInt() == 1), sent.text);
        UPDRAFT_COMPARE(sent.body["help"][0]["state"].asString(), std::string("sent"));
        UPDRAFT_COMPARE(report("", Json::Array{ entry(Store::kOther, request(2)) }).body["accepted"].asInt(),
                        std::int64_t(0)); // for another machine

        const auto all = server.call("GET", "/admin/help", vera);

        REQUIRE_MESSAGE((all.status == 200 && all.body["requests"].size() == 1), all.text);

        const Json& one = all.body["requests"][0];

        UPDRAFT_COMPARE(one["request"]["note"].asString(), answer.note);
        UPDRAFT_COMPARE(one["request"]["problems"][0]["text"].asString(), std::string("Acme: could not install"));

        const std::string path = "/admin/help/" + std::to_string(one["number"].asInt());

        UPDRAFT_COMPARE(server.call("GET", "/admin/help", "").status, 401);
        UPDRAFT_COMPARE(server.call("POST", path, vera, Json().set("state", "taken")).status, 403);

        for (const char* bad : { "sent", "", "open" })
        {
            UPDRAFT_COMPARE(server.call("POST", path, oscar, Json().set("state", bad)).status, 400);
        }

        UPDRAFT_COMPARE(server.call("POST", "/admin/help/x", oscar, Json().set("state", "taken")).status, 400);
        UPDRAFT_COMPARE(server.call("POST", "/admin/help/999", oscar, Json().set("state", "taken")).status, 404);
        UPDRAFT_COMPARE(server.call("POST", path, oscar, Json().set("state", "taken")).status, 200);
        UPDRAFT_COMPARE(server.call("POST", path, oscar, Json().set("state", "taken")).status, 409);
        UPDRAFT_COMPARE(server.call("GET", "/admin/help", vera).body["requests"][0]["by"].asString(),
                        std::string("oscar"));
        UPDRAFT_COMPARE(report("", Json::Array{}).body["help"][0]["state"].asString(), std::string("taken"));
        REQUIRE(
            !Text::contains(report("", Json::Array{}).body["help"].dump(), "oscar")); // the machine hears that, not who

        const auto ctl = [&](std::vector<std::string> args)
        {
            args.insert(args.begin(),
            {
                "fleet", "help", "--server", server.base(), "--token-file", ::updraft::test::tokenFile(oscar)
            });

            test::Process process;

            process.start(UPDRAFTCTL_EXE, args);
            REQUIRE(process.waitForFinished(60000));
            return std::pair(process.exitCode(), process.readAllStandardOutput() + process.readAllStandardError());
        };

        const auto listed = ctl({});

        REQUIRE_MESSAGE((listed.first == 0 && Text::contains(listed.second, "taken by oscar") &&
                         Text::contains(listed.second, "    second line\n") &&
                         Text::contains(listed.second, "could not install")),
                        listed.second);
        UPDRAFT_COMPARE(ctl({ "--take", "x" }).first, 2);
        UPDRAFT_COMPARE(ctl({ "--take", "1", "--close", "1" }).first, 2);
        UPDRAFT_COMPARE(ctl({ "--close", std::to_string(one["number"].asInt()) }).second, std::string("closed\n"));
        UPDRAFT_COMPARE(ctl({}).second, std::string("nobody asks for help\n"));
        REQUIRE(Text::contains(ctl({ "--closed" }).second, "closed by oscar"));

        const std::string audit = server.call("GET", "/admin/audit", server.token("alice")).text;

        REQUIRE((Text::contains(audit, "help-taken") && Text::contains(audit, "help-closed") &&
                 !Text::contains(audit, "Paper jam")));
    }

    void anAlertNamesTheMachineAndNotTheNote()
    {
        test::TempDir dir;
        test::MailSink sink;
        test::AccountsServer server(dir.filePath("fleet.sqlite"));

        server.start();
        server.add("alice", accounts::Role::Admin);
        server.add("oscar", accounts::Role::Operator);

        const std::string alice = server.token("alice");
        const std::string oscar = server.token("oscar");

        const auto look = [&](int minutes)
        {
            const auto tickAlerts = [&]
            {
                server.server().alerts().tick(Time::now() + std::chrono::minutes(minutes));
            };

            server.server().exclusively(tickAlerts);
            test::Wait::wait(150);
        };

        const auto post = [&](Json e)
        {
            return server.call("POST", "/v1/report", "", Json().set("reports", Json::Array{ std::move(e) }))
                .body["accepted"]
                .asInt();
        };

        UPDRAFT_COMPARE(post(Json()
                                 .set("type", "telemetry")
                                 .set("machine", Store::kMachine)
                                 .set("platform", "macos-arm64")
                                 .set("agent", "1.0.0")
                                 .set("label", "Front desk")
                                 .set("facts", Json().set("disk.free_gb", 4))),
                        std::int64_t(1));
        UPDRAFT_COMPARE(post(entry(Store::kMachine, request(1, "SECRET-NOTE"))), std::int64_t(1));
        look(1);
        UPDRAFT_COMPARE(server.call("GET", "/admin/alerts", oscar).body["alerts"].size(),
                        std::size_t(0)); // nobody asked to be told

        fleet::AlertSettings want;
        want.help = true;

        want.mail =
        {
            true,
            "127.0.0.1",
            sink.port(),
            "none",
            "",
            "",
            false,
            "u@example.com",
            {
                "a@example.com"
            }
        };

        const auto saved = server.call("PUT", "/admin/alerts/settings", alice, want.toJson(true));

        REQUIRE_MESSAGE(saved.status == 200, saved.text);
        REQUIRE(server.call("GET", "/admin/alerts/settings", alice).body["settings"]["help"].asBool());
        UPDRAFT_COMPARE(post(entry(Store::kMachine, request(2, "SECRET-NOTE"))), std::int64_t(1));

        for (int i = 2; i < 5; ++i)
        {
            look(i);
        }

        UPDRAFT_TRY_COMPARE(sink.mails().empty(), false, 5000);

        const std::string text = sink.mails()[0].subject() + sink.mails()[0].text();

        REQUIRE_MESSAGE((Text::contains(text, "Front desk") && Text::contains(text, "Asks for help") &&
                         !Text::contains(text, "SECRET")),
                        text);

        const std::size_t open = server.call("GET", "/admin/alerts", oscar).body["alerts"].size();

        REQUIRE(open > 0);

        const Json asked = server.call("GET", "/admin/help", oscar).body["requests"];

        UPDRAFT_COMPARE(asked.size(), std::size_t(2));

        for (const Json& r : asked.array())
        {
            UPDRAFT_COMPARE(server
                                .call("POST", "/admin/help/" + std::to_string(r["number"].asInt()), oscar,
                                      Json().set("state", "taken"))
                                .status,
                            200);
        }

        look(20);
        UPDRAFT_COMPARE(server.call("GET", "/admin/alerts", oscar).body["alerts"].size(),
                        std::size_t(0)); // somebody has it
        look(40);
        UPDRAFT_COMPARE(sink.mails().size(), std::size_t(1)); // and that is no news
    }

    // Times as administrator: what is kept, what the history says, and what an alert is raised for, also when all was
    // over before the server heard.
    void timesAsAdministrator()
    {
        for (const std::string& url : Store::urls())
        {
            Store currentStore(url);
            const AdminTermStore store(*currentStore.db);

            REQUIRE((store.createTables() && MachineChanges(*currentStore.db).createTables()));

            const auto report = [&](const std::vector<AdminTerm>& all, base::TimePoint at)
            {
                return currentStore.reports->store(Json(Json::Array{ terms(Store::kMachine, all) }), at);
            };

            const auto history = [&]
            {
                bool more = false;

                return MachineChanges(*currentStore.db).list(Store::kMachine, 0, 50, &more);
            };

            const auto kinds = [&](base::TimePoint at)
            {
                std::string all;

                for (const auto& e : store.events(at))
                {
                    all += e.key.substr(0, e.key.find(':')) + ' ';
                }

                return all;
            };

            AdminTerm one = term(1);

            UPDRAFT_COMPARE(report({ one }, currentStore.now), 1);
            UPDRAFT_COMPARE(history()[0]["after"].asString(),
                            std::string("for 1 hour, allowed beforehand: a printer")); // the first of all is news, too
            UPDRAFT_COMPARE(report({ one }, currentStore.now), 1);
            UPDRAFT_COMPARE(history().size(), std::size_t(1));
            UPDRAFT_COMPARE(kinds(currentStore.now + std::chrono::hours(5)),
                            std::string("rights ")); // as long as it runs
            one.state = AdminTerm::State::Kept;
            one.trouble = "last-admin";
            UPDRAFT_COMPARE(report({ one }, currentStore.now + std::chrono::hours(1)), 1);
            UPDRAFT_COMPARE(kinds(currentStore.now + std::chrono::hours(5)), std::string("rights kept "));
            one.state = AdminTerm::State::Ended;
            one.trouble.clear();
            one.ended = "2026-12-21T13:30:00Z";
            one.end = "time";
            one.added = { "sly" };

            AdminTerm two = one; // all of it while offline
            two.id = idOf(2);
            two.account = "bob";

            two.added.clear();

            const auto later = currentStore.now + std::chrono::hours(2);

            UPDRAFT_COMPARE(report({ one, two }, later), 1);
            UPDRAFT_COMPARE(kinds(later), std::string("added rights "));
            UPDRAFT_COMPARE(kinds(later + std::chrono::hours(2)), std::string("added "));
            UPDRAFT_COMPARE(kinds(later + std::chrono::hours(25)), std::string());
            UPDRAFT_COMPARE(history().size(), std::size_t(5));
            REQUIRE(Text::contains(history().dump(), "ended (time), new administrators: sly"));
            UPDRAFT_COMPARE(store.all().at(Store::kMachine).size(), std::size_t(2));
            UPDRAFT_COMPARE(report({ term(3) }, later), 1);
            UPDRAFT_COMPARE(store.all().at(Store::kMachine).size(), std::size_t(3)); // what the machine forgot stays
            UPDRAFT_COMPARE(report({ term(4) }, later), 1);
            UPDRAFT_COMPARE(store.all().at(Store::kMachine).size(), std::size_t(3)); // but nothing runs for ever

            AdminTerm bad = term(5);
            bad.account = "a\nb";

            UPDRAFT_COMPARE(report({ bad }, later), 0);
            UPDRAFT_COMPARE(store.removeOld("2027-01-01T00:00:00Z", 100), std::int64_t(2)); // the one that runs stays
        }
    }

    // Who asks for rights is the machine's word, and what is asked for has to make sense.
    void askingForRights()
    {
        HelpRequest answer = request(1);
        answer.subject = HelpRequest::kRights;

        UPDRAFT_COMPARE(answer.problem(), std::string("rights"));
        answer.account = "anna";
        answer.minutes = 60;
        UPDRAFT_COMPARE(answer.problem(), std::string());
        REQUIRE(HelpRequest::read(answer.toJson()) == answer);
        answer.minutes = 0;
        REQUIRE(!HelpRequest::read(answer.toJson()));

        HelpRequest other = request(2);
        other.account = "anna";

        UPDRAFT_COMPARE(other.problem(), std::string("rights"));
    }
};

UPDRAFT_CASE(TstHelp, whatIsStoredAndHowMany)
UPDRAFT_CASE(TstHelp, theyGoWithTime)
UPDRAFT_CASE(TstHelp, theApi)
UPDRAFT_CASE(TstHelp, anAlertNamesTheMachineAndNotTheNote)
UPDRAFT_CASE(TstHelp, timesAsAdministrator)
UPDRAFT_CASE(TstHelp, askingForRights)
