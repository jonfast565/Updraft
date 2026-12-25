#include "updraft/fleet/CommandBuilder.h"
#include "updraft/fleet/TaskBook.h"

#include "Utility.h"
#include "Test.h"
#include "TestFleet.h"

using namespace updraft;
using namespace updraft::fleet;
using base::Json;
using base::TimePoint;
using std::chrono::hours;
using std::chrono::minutes;

// Messages, the times of scheduled scripts, and the book a machine keeps of them.
class TstTasks {
    static TimePoint utc(const char *iso) { return *base::Time::parseIso(iso); }
    static std::string iso(const std::optional<TimePoint> &t) { return t ? base::Time::toIso(*t) : "-"; }
    static TaskSchedule read(const std::string &json, TimePoint issued)
    {
        TaskSchedule s;
        std::string why;
        REQUIRE_MESSAGE(TaskSchedule::read(*Json::parse(json), issued, &s, &why), why);
        return s;
    }
    static std::string refusal(const std::string &json, TimePoint issued)
    {
        TaskSchedule s;
        std::string why;
        return TaskSchedule::read(*Json::parse(json), issued, &s, &why) ? "" : why;
    }
    static CommandTarget everyone()
    {
        CommandTarget t;
        t.all = true;
        return t;
    }
    static Command task(const std::string &id, const TaskSchedule &s, TimePoint issued)
    {
        Command c;
        c.id = id;
        c.account = "alex";
        c.serial = 1;
        c.action = CommandAction::RunScript;
        c.script.interpreter = "sh";
        c.script.body = "true\n";
        c.schedule = s;
        c.issued = issued;
        c.expires = issued + hours(24);
        c.allMachines = true;
        return c;
    }
    static SignedBy by(std::vector<std::string> ids)
    {
        SignedBy b;
        for (const std::string &id : ids) b.signers.push_back({id, {}, {}});
        return b;
    }

public:
    void initTestCase() { test::Env::set("TZ", "Europe/Berlin"); }

    void messagesAreCheckedAndTravel()
    {
        const TimePoint now = utc("2026-12-20T12:00:00Z");
        const UserMessage m{"Printer moved", "It is on the 2nd floor now.\nAsk at the desk.", true};
        const auto built = CommandBuilder::buildMessage(m, everyone(), now, 3);
        REQUIRE_MESSAGE(built.command, built.error);
        Command c = *built.command;
        c.account = "alex";
        std::string why;
        const auto back = CommandCodec::decode(CommandCodec::encode(c), &why);
        REQUIRE_MESSAGE(back, why);
        REQUIRE(back->message == m);
        REQUIRE(CommandBuilder::repeatable(CommandAction::Message));
        REQUIRE(!CommandBuilder::build(CommandAction::Message, {}, {}, everyone(), false, now, 3).command);
        for (const UserMessage &bad : {UserMessage{"", "x"}, UserMessage{"x", " \n"}, UserMessage{"a\nb", "x"}, UserMessage{"x", "a\tb"}, UserMessage{"x", "a\x1b[1m"},
                                       UserMessage{"x", "\xff"}, UserMessage{std::string(81, 'a'), "x"}, UserMessage{"x", std::string(501, 'a')}})
            REQUIRE(!CommandBuilder::buildMessage(bad, everyone(), now, 3).command);
        for (const char *bad : {R"([])", R"({"title":"a"})", R"({"title":"a","text":1})", R"({"title":"a","text":"b","urgent":"yes"})", R"({"title":"a","text":"b","link":"https://x"})"}) {
            UserMessage out;
            REQUIRE_MESSAGE(!UserMessage::read(*Json::parse(bad), &out, &why), bad);
        }
        Json elsewhere = *Json::parse(CommandCodec::encode(c));
        elsewhere.set("action", "check-now");
        REQUIRE(!CommandCodec::decode(elsewhere.dump(), &why));
    }

    void schedulesAreCheckedAndTravel()
    {
        const TimePoint issued = utc("2026-12-20T12:00:00Z");
        const std::string until = R"(,"until":"2027-03-01T00:00:00Z"})";
        for (const std::string &good : {R"({"name":"Clean up","kind":"daily","at":"03:00","days":["mon","sun"],"window_minutes":60)" + until, R"({"name":"Ü","kind":"every","minutes":15)" + until,
                                        std::string(R"({"name":"Once","kind":"once","at":"2026-12-31T03:00","window_minutes":120})")}) {
            const TaskSchedule s = read(good, issued);
            REQUIRE(read(TaskSchedule::toJson(s).dump(), issued) == s);
        }
        for (const std::string &bad : {R"({"name":"a","kind":"weekly","at":"03:00")" + until, R"({"name":"","kind":"daily","at":"03:00")" + until, R"({"name":"a","kind":"daily","at":"24:00")" + until,
                                       R"({"name":"a","kind":"daily","at":"3:00")" + until, R"({"name":"a","kind":"daily","at":"03:00","days":[])" + until, R"({"name":"a","kind":"daily","at":"03:00","days":["mon","mon"])" + until,
                                       R"({"name":"a","kind":"daily","at":"03:00","window_minutes":1440)" + until, R"({"name":"a","kind":"daily","at":"03:00","minutes":60)" + until,
                                       R"({"name":"a","kind":"every","minutes":14)" + until, R"({"name":"a","kind":"every","minutes":10081)" + until, R"({"name":"a","kind":"every","minutes":60,"at":"03:00")" + until,
                                       std::string(R"({"name":"a","kind":"every","minutes":60})"), std::string(R"({"name":"a","kind":"every","minutes":60,"until":"2026-12-20T12:00:00Z"})"),
                                       std::string(R"({"name":"a","kind":"every","minutes":60,"until":"2028-01-01T00:00:00Z"})"), std::string(R"({"name":"a","kind":"once","at":"2026-12-31T03:00:00Z"})"),
                                       std::string(R"({"name":"a","kind":"once","at":"2026-02-30T03:00"})"), std::string(R"({"name":"a","kind":"once","at":"2026-12-01T03:00"})"), std::string(R"({"name":"a","kind":"once","at":"2029-12-01T03:00"})"),
                                       R"({"name":"a","kind":"once","at":"2026-12-31T03:00")" + until})
            REQUIRE_MESSAGE(!refusal(bad, issued).empty(), bad);

        const TaskSchedule s = read(R"({"name":"Clean up","kind":"daily","at":"03:00")" + until, issued);
        Command c = task("cmd-1", s, issued);
        std::string why;
        const auto back = CommandCodec::decode(CommandCodec::encode(c), &why);
        REQUIRE_MESSAGE(back, why);
        REQUIRE((back->schedule && *back->schedule == s));
        UPDRAFT_COMPARE(CommandCodec::encode(*back), CommandCodec::encode(c));   // a second signer sees all of it
        c.id = std::string(48, 'a');
        REQUIRE(!CommandCodec::decode(CommandCodec::encode(c), &why));
        c.id = "cmd-1.20261231T030000Z";   // it would pass for a run of another one
        c.schedule.reset();
        REQUIRE(!CommandCodec::decode(CommandCodec::encode(c), &why));
        c.id = "cmd-1";
        c.action = CommandAction::CheckNow;
        c.schedule = s;
        REQUIRE(!CommandCodec::decode(CommandCodec::encode(c), &why));
    }

    void aSlotIsOnTheMachinesOwnClock()
    {
        const TimePoint issued = utc("2026-12-20T12:00:00Z");   // a Sunday
        const TaskSchedule s = read(R"({"name":"a","kind":"daily","at":"23:30","days":["mon"],"window_minutes":60,"until":"2027-12-20T00:00:00Z"})", issued);
        UPDRAFT_COMPARE(iso(s.next(issued, issued)), "2026-12-21T22:30:00Z");
        UPDRAFT_COMPARE(iso(s.slot(utc("2026-12-21T22:29:59Z"), issued)), "-");
        UPDRAFT_COMPARE(iso(s.slot(utc("2026-12-21T23:15:00Z"), issued)), "2026-12-21T22:30:00Z");   // after midnight it is still Monday's
        UPDRAFT_COMPARE(iso(s.slot(utc("2026-12-21T23:30:00Z"), issued)), "-");
        UPDRAFT_COMPARE(iso(s.next(utc("2026-12-21T22:30:00Z"), issued)), "2026-12-28T22:30:00Z");
        UPDRAFT_COMPARE(iso(s.next(utc("2027-07-01T00:00:00Z"), issued)), "2027-07-05T21:30:00Z");   // summer time
        UPDRAFT_COMPARE(iso(s.next(utc("2027-12-14T00:00:00Z"), issued)), "-");
        // 02:30 does not exist on this night, and comes twice on the other
        const TaskSchedule gap = read(R"({"name":"a","kind":"daily","at":"02:30","until":"2027-12-20T00:00:00Z"})", issued);
        UPDRAFT_COMPARE(iso(gap.next(utc("2027-03-27T12:00:00Z"), issued)), "2027-03-28T01:30:00Z");
        UPDRAFT_COMPARE(iso(gap.next(utc("2027-10-30T12:00:00Z"), issued)), "2027-10-31T00:30:00Z");
        UPDRAFT_COMPARE(iso(gap.next(utc("2027-10-31T00:30:00Z"), issued)), "2027-11-01T01:30:00Z");
        // a slot that had begun before it was issued is not made up for
        const TaskSchedule noon = read(R"({"name":"a","kind":"daily","at":"12:59","until":"2027-12-20T00:00:00Z"})", issued);
        UPDRAFT_COMPARE(iso(noon.slot(utc("2026-12-20T12:05:00Z"), issued)), "-");
    }

    void everyAndOnceKeepTheirSlots()
    {
        const TimePoint issued = utc("2026-12-20T12:00:00Z");
        const TaskSchedule s = read(R"({"name":"a","kind":"every","minutes":60,"until":"2026-12-20T15:00:00Z"})", issued);
        UPDRAFT_COMPARE(iso(s.slot(utc("2026-12-20T12:59:59Z"), issued)), "-");
        UPDRAFT_COMPARE(iso(s.slot(utc("2026-12-20T14:59:59Z"), issued)), "2026-12-20T14:00:00Z");
        UPDRAFT_COMPARE(iso(s.next(utc("2026-12-20T13:00:00Z"), issued)), "2026-12-20T14:00:00Z");
        UPDRAFT_COMPARE(iso(s.next(utc("2026-12-20T14:00:00Z"), issued)), "-");
        const TaskSchedule once = read(R"({"name":"a","kind":"once","at":"2026-12-31T03:00","window_minutes":30})", issued);
        UPDRAFT_COMPARE(iso(once.next(issued, issued)), "2026-12-31T02:00:00Z");
        UPDRAFT_COMPARE(iso(once.slot(utc("2026-12-31T02:29:00Z"), issued)), "2026-12-31T02:00:00Z");
        UPDRAFT_COMPARE(iso(once.slot(utc("2026-12-31T02:30:00Z"), issued)), "-");
        UPDRAFT_COMPARE(iso(once.over()), "2026-12-31T15:30:00Z");
        UPDRAFT_COMPARE(once.describe(), "Once, 2026-12-31 at 03:00");
        UPDRAFT_COMPARE(s.describe(), "Every hour");
    }

    void aRunHasAnIdOfItsOwn()
    {
        const std::string id = TaskRun::id("cmd-0123456789abcdef", utc("2026-12-31T03:00:00Z"));
        UPDRAFT_COMPARE(id, "cmd-0123456789abcdef.20261231T030000Z");
        UPDRAFT_COMPARE(TaskRun::taskOf(id), "cmd-0123456789abcdef");
        REQUIRE(CommandCodec::validId(TaskRun::id(std::string(TaskRun::kMaxTaskId, 'a'), utc("2026-12-31T03:00:00Z"))));
        for (const char *no : {"cmd-0123456789abcdef", ".20261231T030000Z", "a.20261231X030000Z", ""}) UPDRAFT_COMPARE(TaskRun::taskOf(no), "");
    }

    void theBookRunsEachSlotOnce()
    {
        const TimePoint issued = utc("2026-12-20T12:00:00Z"), at2 = utc("2026-12-20T14:10:00Z");
        const TaskSchedule hourly = read(R"({"name":"a","kind":"every","minutes":60,"until":"2026-12-20T16:00:00Z"})", issued);
        TaskBook book;
        REQUIRE(book.dump().empty());
        UPDRAFT_COMPARE(book.add(task("cmd-1", hourly, issued), by({"alex"})), "");
        REQUIRE(!book.due(utc("2026-12-20T12:30:00Z")));
        const ScheduledTask *t = book.due(at2);
        REQUIRE(t);
        UPDRAFT_COMPARE(book.begin("cmd-1", *t->due(at2)), "cmd-1.20261220T140000Z");
        REQUIRE(!book.due(at2));
        TaskBook again;                      // a restart in the middle of it
        REQUIRE(again.restore(book.dump()));
        REQUIRE(!again.due(at2));
        REQUIRE(again.due(utc("2026-12-20T15:00:00Z")));
        REQUIRE(again.setPaused("cmd-1", true));
        REQUIRE(!again.setPaused("cmd-1", true));
        REQUIRE(!again.due(utc("2026-12-20T15:00:00Z")));
        REQUIRE(again.takeOver(utc("2026-12-20T15:59:00Z")).empty());
        REQUIRE(again.takeOver(utc("2026-12-20T17:00:00Z")).size() == 1u);
        REQUIRE(again.all().empty());
        REQUIRE(!again.remove("cmd-1"));
        for (std::size_t i = 0; i < TaskBook::kMost; ++i) UPDRAFT_COMPARE(again.add(task("cmd-" + std::to_string(i), hourly, issued), by({"alex"})), "");
        UPDRAFT_COMPARE(again.add(task("cmd-more", hourly, issued), by({"alex"})), "too-many");
    }

    void aDamagedBookRunsNothing()
    {
        const TimePoint issued = utc("2026-12-20T12:00:00Z");
        TaskBook book;
        book.add(task("cmd-1", read(R"({"name":"a","kind":"every","minutes":60,"until":"2026-12-20T16:00:00Z"})", issued), issued), by({"alex"}));
        std::string text = book.dump();
        text.replace(text.find("\"sh\""), 4, "\"xx\"");
        REQUIRE(!book.restore(text));
        REQUIRE(book.all().empty());
        REQUIRE(!book.restore("{"));
    }

    void itRunsOnlyWhileItsSignersMay()
    {
        const TimePoint now = base::Time::now();
        test::TestFleet f(now);
        f.person("alex", {"command:run-script"}, "Alex");
        f.person("sam", {"command:run-script"});
        TaskSchedule s;
        s.name = "a";
        s.kind = TaskSchedule::Kind::Every;
        s.until = now + hours(24 * 200);
        TaskBook book;
        book.add(task("cmd-1", s, now), by({"alex"}));
        const ScheduledTask &t = *book.find("cmd-1");
        SignedBy who;
        using S = TaskBook::Standing;
        REQUIRE(TaskBook::standing(t, f.trust(), "ab12", now, &who) == S::Good);
        UPDRAFT_COMPARE(who.describe(), "Alex");
        REQUIRE(who.keys().size() == 1u);
        REQUIRE(TaskBook::standing(t, Trust(), "ab12", now, &who) == S::Wait);
        REQUIRE(TaskBook::standing(t, f.trust(), "ab12", now + hours(24 * 100), &who) == S::Wait);   // their certificate ended
        f.file.cosign = {"run-script"};
        REQUIRE(TaskBook::standing(t, f.trust(), "ab12", now, &who) == S::Ended);
        f.file.cosign.clear();
        f.account("alex").may = {"command:install"};
        REQUIRE(TaskBook::standing(t, f.trust(), "ab12", now, &who) == S::Ended);
        f.account("alex").may = {"command:run-script"};
        f.account("alex").allMachines = false;
        f.account("alex").machines = {"ffffffff"};
        REQUIRE(TaskBook::standing(t, f.trust(), "ab12ab12", now, &who) == S::Ended);
    }
};

UPDRAFT_CASE(TstTasks, messagesAreCheckedAndTravel)
UPDRAFT_CASE(TstTasks, schedulesAreCheckedAndTravel)
UPDRAFT_CASE(TstTasks, aSlotIsOnTheMachinesOwnClock)
UPDRAFT_CASE(TstTasks, everyAndOnceKeepTheirSlots)
UPDRAFT_CASE(TstTasks, aRunHasAnIdOfItsOwn)
UPDRAFT_CASE(TstTasks, theBookRunsEachSlotOnce)
UPDRAFT_CASE(TstTasks, aDamagedBookRunsNothing)
UPDRAFT_CASE(TstTasks, itRunsOnlyWhileItsSignersMay)
