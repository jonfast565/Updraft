// Requests for help from people at the machines: what is stored and what isn't, who may take and close them, what goes back to the machine,
// and that an alert about one names no word of its note.
#include "../accounts/AccountsServer.h"
#include "AlertDesk.h"
#include "HelpDesk.h"
#include "HelpStore.h"
#include "StoreFixture.h"

#include "ChildProcess.h"
#include "Files.h"
#include "MailSink.h"
#include "Utility.h"

using namespace updraft;
using base::Json;
using base::Text;
using base::Time;
using test::Store;

namespace {

std::string idOf(int n) { std::string s = std::to_string(n); return std::string(16 - s.size(), '0') + s; }

HelpRequest request(int n, const std::string &note = "It beeps") { return {idOf(n), "2026-12-21T11:59:00Z", "device", note, {}}; }

Json entry(const std::string &machine, const HelpRequest &r) { return Json().set("type", "help_request").set("machine", machine).set("request", r.toJson()); }

} // namespace

class TstHelp {
public:
    void whatIsStoredAndHowMany()
    {
        for (const std::string &url : Store::urls()) {
            Store s(url);
            const HelpStore help(*s.db);
            REQUIRE(help.createTables());
            const auto report = [&](const Json &e, base::TimePoint at) { return s.reports->store(Json(Json::Array{e}), at); };
            for (int i = 1; i <= 5; ++i) UPDRAFT_COMPARE(report(entry(Store::kMachine, request(i)), s.now), 1);
            UPDRAFT_COMPARE(report(entry(Store::kMachine, request(5)), s.now), 1);         // its answer was lost: taken, not doubled
            UPDRAFT_COMPARE(help.list(true).size(), std::size_t(5));
            UPDRAFT_COMPARE(report(entry(Store::kMachine, request(6)), s.now), 0);         // the sixth of a day
            UPDRAFT_COMPARE(report(entry(Store::kOther, request(6)), s.now), 1);           // of another machine
            UPDRAFT_COMPARE(report(entry(Store::kMachine, request(6)), s.now + std::chrono::hours(25)), 1);
            HelpRequest bad = request(7);
            bad.subject = "nonsense";
            UPDRAFT_COMPARE(report(entry(Store::kOther, bad), s.now), 0);
            UPDRAFT_COMPARE(report(entry(Store::kOther, request(7, std::string(1001, 'x'))), s.now), 0);
            UPDRAFT_COMPARE(report(entry("not a machine", request(7)), s.now), 0);

            std::string machine;
            const std::string now = Time::toIso(s.now);
            const std::int64_t first = help.list(true).back().number;
            REQUIRE(help.move(first, HelpState::State::Taken, "oscar", now, &machine) == HelpStore::Moved::Done);
            UPDRAFT_COMPARE(machine, Store::kMachine);
            REQUIRE(help.move(first, HelpState::State::Taken, "oscar", now, &machine) == HelpStore::Moved::Already);
            REQUIRE(help.move(first, HelpState::State::Taken, "alice", now, &machine) == HelpStore::Moved::Done);     // somebody else goes on with it
            REQUIRE(help.move(first, HelpState::State::Closed, "alice", now, &machine) == HelpStore::Moved::Done);
            REQUIRE(help.move(first, HelpState::State::Taken, "oscar", now, &machine) == HelpStore::Moved::Already);  // closed stays closed
            REQUIRE(help.move(999999, HelpState::State::Taken, "oscar", now, &machine) == HelpStore::Moved::Unknown);
            UPDRAFT_COMPARE(help.list(false).size(), std::size_t(6));
            UPDRAFT_COMPARE(help.waiting().size(), std::size_t(6));
            const auto states = HelpState::read(help.states(Store::kMachine));
            REQUIRE((states && states->size() == 6 && states->back().id == idOf(1) && states->back().state == HelpState::State::Closed));
            UPDRAFT_COMPARE(help.states(Store::kOther).size(), std::size_t(1));            // each machine hears of its own
        }
    }

    void theyGoWithTime()
    {
        for (const std::string &url : Store::urls()) {
            RetentionPolicy ten;
            ten.helpDays = 10;
            Store s(url, ten);
            REQUIRE(HelpStore(*s.db).createTables());
            const auto at = [&](int n, int days) { UPDRAFT_COMPARE(s.reports->store(Json(Json::Array{entry(Store::kMachine, request(n))}), s.daysAgo(days)), 1); };
            at(1, 30);
            at(2, 3);
            while (s.retention->step(s.now)) {}
            const auto left = HelpStore(*s.db).list(true);
            REQUIRE((left.size() == 1 && left[0].request.id == idOf(2)));
        }
    }

    // Who may do what, what comes back to the machine, and what the command line shows.
    void theApi()
    {
        test::TempDir dir;
        test::AccountsServer s(dir.filePath("fleet.sqlite"));
        s.start();
        s.add("alice", accounts::Role::Admin);
        s.add("oscar", accounts::Role::Operator);
        s.add("vera", accounts::Role::Viewer);
        const std::string oscar = s.token("oscar"), vera = s.token("vera");
        const auto report = [&](const std::string &seen, Json reports) {
            return s.call("POST", "/v1/report", "", Json().set("machine", Store::kMachine).set("host_groups", Json::Array{}).set("help_seen", seen).set("reports", std::move(reports)));
        };
        HelpRequest r = request(1, "Paper jam\n\x1b[31mred");
        r.problems = {HelpRequest::problemLine("2026-12-21T11:00:00Z", "Acme: could not install")};
        REQUIRE(!r.problem().empty());                                                       // a control character is refused, not cleaned
        r.note = "Paper jam\nsecond line";
        REQUIRE_MESSAGE(r.problem().empty(), r.problem());
        const auto sent = report("", Json::Array{entry(Store::kMachine, r)});
        REQUIRE_MESSAGE((sent.status == 200 && sent.body["accepted"].asInt() == 1), sent.text);
        UPDRAFT_COMPARE(sent.body["help"][0]["state"].asString(), std::string("sent"));
        UPDRAFT_COMPARE(report("", Json::Array{entry(Store::kOther, request(2))}).body["accepted"].asInt(), std::int64_t(0));   // for another machine

        const auto all = s.call("GET", "/admin/help", vera);
        REQUIRE_MESSAGE((all.status == 200 && all.body["requests"].size() == 1), all.text);
        const Json &one = all.body["requests"][0];
        UPDRAFT_COMPARE(one["request"]["note"].asString(), r.note);
        UPDRAFT_COMPARE(one["request"]["problems"][0]["text"].asString(), std::string("Acme: could not install"));
        const std::string path = "/admin/help/" + std::to_string(one["number"].asInt());
        UPDRAFT_COMPARE(s.call("GET", "/admin/help", "").status, 401);
        UPDRAFT_COMPARE(s.call("POST", path, vera, Json().set("state", "taken")).status, 403);
        for (const char *bad : {"sent", "", "open"}) UPDRAFT_COMPARE(s.call("POST", path, oscar, Json().set("state", bad)).status, 400);
        UPDRAFT_COMPARE(s.call("POST", "/admin/help/x", oscar, Json().set("state", "taken")).status, 400);
        UPDRAFT_COMPARE(s.call("POST", "/admin/help/999", oscar, Json().set("state", "taken")).status, 404);
        UPDRAFT_COMPARE(s.call("POST", path, oscar, Json().set("state", "taken")).status, 200);
        UPDRAFT_COMPARE(s.call("POST", path, oscar, Json().set("state", "taken")).status, 409);
        UPDRAFT_COMPARE(s.call("GET", "/admin/help", vera).body["requests"][0]["by"].asString(), std::string("oscar"));
        UPDRAFT_COMPARE(report("", Json::Array{}).body["help"][0]["state"].asString(), std::string("taken"));
        REQUIRE(!Text::contains(report("", Json::Array{}).body["help"].dump(), "oscar"));           // the machine hears that, not who

        const auto ctl = [&](std::vector<std::string> args) {
            args.insert(args.begin(), {"fleet", "help", "--server", s.base(), "--token", oscar});
            test::Process p;
            p.start(UPDRAFTCTL_EXE, args);
            REQUIRE(p.waitForFinished(60000));
            return std::pair(p.exitCode(), p.readAllStandardOutput() + p.readAllStandardError());
        };
        const auto listed = ctl({});
        REQUIRE_MESSAGE((listed.first == 0 && Text::contains(listed.second, "taken by oscar") && Text::contains(listed.second, "    second line\n") && Text::contains(listed.second, "could not install")), listed.second);
        UPDRAFT_COMPARE(ctl({"--take", "x"}).first, 2);
        UPDRAFT_COMPARE(ctl({"--take", "1", "--close", "1"}).first, 2);
        UPDRAFT_COMPARE(ctl({"--close", std::to_string(one["number"].asInt())}).second, std::string("closed\n"));
        UPDRAFT_COMPARE(ctl({}).second, std::string("nobody asks for help\n"));
        REQUIRE(Text::contains(ctl({"--closed"}).second, "closed by oscar"));
        const std::string audit = s.call("GET", "/admin/audit", s.token("alice")).text;
        REQUIRE((Text::contains(audit, "help-taken") && Text::contains(audit, "help-closed") && !Text::contains(audit, "Paper jam")));
    }

    void anAlertNamesTheMachineAndNotTheNote()
    {
        test::TempDir dir;
        test::MailSink sink;
        test::AccountsServer s(dir.filePath("fleet.sqlite"));
        s.start();
        s.add("alice", accounts::Role::Admin);
        s.add("oscar", accounts::Role::Operator);
        const std::string alice = s.token("alice"), oscar = s.token("oscar");
        const auto look = [&](int minutes) {
            s.server().exclusively([&] { s.server().alerts().tick(Time::now() + std::chrono::minutes(minutes)); });
            test::Wait::wait(150);
        };
        const auto post = [&](Json e) { return s.call("POST", "/v1/report", "", Json().set("reports", Json::Array{std::move(e)})).body["accepted"].asInt(); };
        UPDRAFT_COMPARE(post(Json().set("type", "telemetry").set("machine", Store::kMachine).set("platform", "macos-arm64").set("agent", "1.0.0").set("label", "Front desk").set("facts", Json().set("disk.free_gb", 4))), std::int64_t(1));
        UPDRAFT_COMPARE(post(entry(Store::kMachine, request(1, "SECRET-NOTE"))), std::int64_t(1));
        look(1);
        UPDRAFT_COMPARE(s.call("GET", "/admin/alerts", oscar).body["alerts"].size(), std::size_t(0));       // nobody asked to be told
        fleet::AlertSettings want;
        want.help = true;
        want.mail = {true, "127.0.0.1", sink.port(), "none", "", "", false, "u@example.com", {"a@example.com"}};
        const auto saved = s.call("PUT", "/admin/alerts/settings", alice, want.toJson(true));
        REQUIRE_MESSAGE(saved.status == 200, saved.text);
        REQUIRE(s.call("GET", "/admin/alerts/settings", alice).body["settings"]["help"].asBool());
        UPDRAFT_COMPARE(post(entry(Store::kMachine, request(2, "SECRET-NOTE"))), std::int64_t(1));
        for (int i = 2; i < 5; ++i) look(i);
        UPDRAFT_TRY_COMPARE(sink.mails().empty(), false, 5000);
        const std::string text = sink.mails()[0].subject() + sink.mails()[0].text();
        REQUIRE_MESSAGE((Text::contains(text, "Front desk") && Text::contains(text, "Asks for help") && !Text::contains(text, "SECRET")), text);
        const std::size_t open = s.call("GET", "/admin/alerts", oscar).body["alerts"].size();
        REQUIRE(open > 0);
        const Json asked = s.call("GET", "/admin/help", oscar).body["requests"];
        UPDRAFT_COMPARE(asked.size(), std::size_t(2));
        for (const Json &r : asked.array())
            UPDRAFT_COMPARE(s.call("POST", "/admin/help/" + std::to_string(r["number"].asInt()), oscar, Json().set("state", "taken")).status, 200);
        look(20);
        UPDRAFT_COMPARE(s.call("GET", "/admin/alerts", oscar).body["alerts"].size(), std::size_t(0));       // somebody has it
        look(40);
        UPDRAFT_COMPARE(sink.mails().size(), std::size_t(1));                                                // and that is no news
    }
};

UPDRAFT_CASE(TstHelp, whatIsStoredAndHowMany)
UPDRAFT_CASE(TstHelp, theyGoWithTime)
UPDRAFT_CASE(TstHelp, theApi)
UPDRAFT_CASE(TstHelp, anAlertNamesTheMachineAndNotTheNote)
