#include "support/Env.h"
#include "support/Test.h"
#include "support/TestFleet.h"
#include "support/Wait.h"
#include "updraft/fleet/CommandBuilder.h"
#include "updraft/fleet/CommandCodec.h"
#include "updraft/fleet/CommandTarget.h"
#include "updraft/fleet/ScheduledTask.h"
#include "updraft/fleet/TaskBook.h"
#include "updraft/fleet/TaskRun.h"

using namespace updraft;
using namespace updraft::fleet;
using base::Json;
using base::TimePoint;
using std::chrono::hours;
using std::chrono::minutes;

// Messages, the times of scheduled scripts, and the book a machine keeps of them.
class TstTasks
{
    static TimePoint utc(const char* iso) { return *base::Time::parseIso(iso); }

    static std::string iso(const std::optional<TimePoint>& t) { return t ? base::Time::toIso(*t) : "-"; }

    static TaskSchedule read(const std::string& json, TimePoint issued)
    {
        TaskSchedule schedule;
        std::string why;

        REQUIRE_MESSAGE(TaskSchedule::read(*Json::parse(json), issued, &schedule, &why), why);
        return schedule;
    }

    static std::string refusal(const std::string& json, TimePoint issued)
    {
        TaskSchedule schedule;
        std::string why;

        return TaskSchedule::read(*Json::parse(json), issued, &schedule, &why) ? "" : why;
    }

    static CommandTarget everyone()
    {
        CommandTarget target;
        target.all = true;

        return target;
    }

    static Command task(const std::string& id, const TaskSchedule& s, TimePoint issued)
    {
        Command command;
        command.id = id;
        command.account = "alex";
        command.serial = 1;
        command.action = CommandAction::RunScript;
        command.script.interpreter = "sh";
        command.script.body = "true\n";
        command.schedule = s;
        command.issued = issued;
        command.expires = issued + hours(24);
        command.allMachines = true;

        return command;
    }

    static ApprovedBy by(std::vector<std::string> ids)
    {
        ApprovedBy b;

        for (const std::string& id : ids)
        {
            b.approvers.push_back({ id, {}, {} });
        }

        return b;
    }

public:
    void initTestCase() { test::Env::set("TZ", "Europe/Berlin"); }

    void messagesAreCheckedAndTravel()
    {
        const TimePoint now = utc("2026-12-20T12:00:00Z");
        const UserMessage message{ "Printer moved", "It is on the 2nd floor now.\nAsk at the desk.", true };
        const auto built = CommandBuilder::buildMessage(message, everyone(), now, 3);

        REQUIRE_MESSAGE(built.command, built.error);

        Command command = *built.command;
        command.account = "alex";
        std::string why;
        const auto back = CommandCodec::decode(CommandCodec::encode(command), &why);

        REQUIRE_MESSAGE(back, why);
        REQUIRE(back->message == message);
        REQUIRE(CommandBuilder::repeatable(CommandAction::Message));
        REQUIRE(!CommandBuilder::build(CommandAction::Message, {}, {}, everyone(), false, now, 3).command);

        for (const UserMessage& bad :
             {
                 UserMessage{ "", "x" },
                 UserMessage{ "x", " \n" },
                 UserMessage{ "a\nb", "x" },
                 UserMessage{ "x", "a\tb" },
                 UserMessage{ "x", "a\x1b[1m" },
                 UserMessage{ "x", "\xff" },
                 UserMessage{ std::string(81, 'a'), "x" },
                 UserMessage{ "x", std::string(501, 'a') }
             })
        {
            REQUIRE(!CommandBuilder::buildMessage(bad, everyone(), now, 3).command);
        }

        for (const char* bad :
             {
                 R"([])", R"({"title":"a"})", R"({"title":"a","text":1})", R"({"title":"a","text":"b","urgent":"yes"})",
                 R"({"title":"a","text":"b","link":"https://x"})"
             })
        {
            UserMessage out;

            REQUIRE_MESSAGE(!UserMessage::read(*Json::parse(bad), &out, &why), bad);
        }

        Json elsewhere = *Json::parse(CommandCodec::encode(command));

        elsewhere.set("action", "check-now");
        REQUIRE(!CommandCodec::decode(elsewhere.dump(), &why));
    }

    void schedulesAreCheckedAndTravel()
    {
        const TimePoint issued = utc("2026-12-20T12:00:00Z");
        const std::string until = R"(,"until":"2027-03-01T00:00:00Z"})";

        for (const std::string& good :
             {
                 R"({"name":"Clean up","kind":"daily","at":"03:00","days":["mon","sun"],"window_minutes":60)" + until,
                 R"({"name":"Ü","kind":"every","minutes":15)" + until,
                 std::string(R"({"name":"Once","kind":"once","at":"2026-12-31T03:00","window_minutes":120})")
             })
        {
            const TaskSchedule schedule = read(good, issued);

            REQUIRE(read(TaskSchedule::toJson(schedule).dump(), issued) == schedule);
        }

        for (const std::string& bad :
             {
                 R"({"name":"a","kind":"weekly","at":"03:00")" + until,
                 R"({"name":"","kind":"daily","at":"03:00")" + until,
                 R"({"name":"a","kind":"daily","at":"24:00")" + until,
                 R"({"name":"a","kind":"daily","at":"3:00")" + until,
                 R"({"name":"a","kind":"daily","at":"03:00","days":[])" + until,
                 R"({"name":"a","kind":"daily","at":"03:00","days":["mon","mon"])" + until,
                 R"({"name":"a","kind":"daily","at":"03:00","window_minutes":1440)" + until,
                 R"({"name":"a","kind":"daily","at":"03:00","minutes":60)" + until,
                 R"({"name":"a","kind":"every","minutes":14)" + until,
                 R"({"name":"a","kind":"every","minutes":10081)" + until,
                 R"({"name":"a","kind":"every","minutes":60,"at":"03:00")" + until,
                 std::string(R"({"name":"a","kind":"every","minutes":60})"),
                 std::string(R"({"name":"a","kind":"every","minutes":60,"until":"2026-12-20T12:00:00Z"})"),
                 std::string(R"({"name":"a","kind":"every","minutes":60,"until":"2028-01-01T00:00:00Z"})"),
                 std::string(R"({"name":"a","kind":"once","at":"2026-12-31T03:00:00Z"})"),
                 std::string(R"({"name":"a","kind":"once","at":"2026-02-30T03:00"})"),
                 std::string(R"({"name":"a","kind":"once","at":"2026-12-01T03:00"})"),
                 std::string(R"({"name":"a","kind":"once","at":"2029-12-01T03:00"})"),
                 R"({"name":"a","kind":"once","at":"2026-12-31T03:00")" + until
             })
        {
            REQUIRE_MESSAGE(!refusal(bad, issued).empty(), bad);
        }

        const TaskSchedule schedule = read(R"({"name":"Clean up","kind":"daily","at":"03:00")" + until, issued);
        Command command = task("cmd-1", schedule, issued);
        std::string why;
        const auto back = CommandCodec::decode(CommandCodec::encode(command), &why);

        REQUIRE_MESSAGE(back, why);
        REQUIRE((back->schedule && *back->schedule == schedule));
        UPDRAFT_COMPARE(CommandCodec::encode(*back), CommandCodec::encode(command)); // a second signer sees all of it
        command.id = std::string(48, 'a');
        REQUIRE(!CommandCodec::decode(CommandCodec::encode(command), &why));
        command.id = "cmd-1.20261231T030000Z"; // it would pass for a run of another one
        command.schedule.reset();
        REQUIRE(!CommandCodec::decode(CommandCodec::encode(command), &why));
        command.id = "cmd-1";
        command.action = CommandAction::CheckNow;
        command.schedule = schedule;
        REQUIRE(!CommandCodec::decode(CommandCodec::encode(command), &why));
    }

    void aSlotIsOnTheMachinesOwnClock()
    {
        const TimePoint issued = utc("2026-12-20T12:00:00Z"); // a Sunday
        const TaskSchedule schedule = read(
            R"({"name":"a","kind":"daily","at":"23:30","days":["mon"],"window_minutes":60,"until":"2027-12-20T00:00:00Z"})",
            issued);

        UPDRAFT_COMPARE(iso(schedule.next(issued, issued)), "2026-12-21T22:30:00Z");
        UPDRAFT_COMPARE(iso(schedule.slot(utc("2026-12-21T22:29:59Z"), issued)), "-");
        UPDRAFT_COMPARE(iso(schedule.slot(utc("2026-12-21T23:15:00Z"), issued)),
                        "2026-12-21T22:30:00Z"); // after midnight it is still Monday's
        UPDRAFT_COMPARE(iso(schedule.slot(utc("2026-12-21T23:30:00Z"), issued)), "-");
        UPDRAFT_COMPARE(iso(schedule.next(utc("2026-12-21T22:30:00Z"), issued)), "2026-12-28T22:30:00Z");
        UPDRAFT_COMPARE(iso(schedule.next(utc("2027-07-01T00:00:00Z"), issued)), "2027-07-05T21:30:00Z"); // summer time
        UPDRAFT_COMPARE(iso(schedule.next(utc("2027-12-14T00:00:00Z"), issued)), "-");

        // 02:30 does not exist on this night, and comes twice on the other
        const TaskSchedule gap =
            read(R"({"name":"a","kind":"daily","at":"02:30","until":"2027-12-20T00:00:00Z"})", issued);

        UPDRAFT_COMPARE(iso(gap.next(utc("2027-03-27T12:00:00Z"), issued)), "2027-03-28T01:30:00Z");
        UPDRAFT_COMPARE(iso(gap.next(utc("2027-10-30T12:00:00Z"), issued)), "2027-10-31T00:30:00Z");
        UPDRAFT_COMPARE(iso(gap.next(utc("2027-10-31T00:30:00Z"), issued)), "2027-11-01T01:30:00Z");

        // a slot that had begun before it was issued is not made up for
        const TaskSchedule noon =
            read(R"({"name":"a","kind":"daily","at":"12:59","until":"2027-12-20T00:00:00Z"})", issued);

        UPDRAFT_COMPARE(iso(noon.slot(utc("2026-12-20T12:05:00Z"), issued)), "-");
    }

    void everyAndOnceKeepTheirSlots()
    {
        const TimePoint issued = utc("2026-12-20T12:00:00Z");
        const TaskSchedule schedule =
            read(R"({"name":"a","kind":"every","minutes":60,"until":"2026-12-20T15:00:00Z"})", issued);

        UPDRAFT_COMPARE(iso(schedule.slot(utc("2026-12-20T12:59:59Z"), issued)), "-");
        UPDRAFT_COMPARE(iso(schedule.slot(utc("2026-12-20T14:59:59Z"), issued)), "2026-12-20T14:00:00Z");
        UPDRAFT_COMPARE(iso(schedule.next(utc("2026-12-20T13:00:00Z"), issued)), "2026-12-20T14:00:00Z");
        UPDRAFT_COMPARE(iso(schedule.next(utc("2026-12-20T14:00:00Z"), issued)), "-");

        const TaskSchedule once =
            read(R"({"name":"a","kind":"once","at":"2026-12-31T03:00","window_minutes":30})", issued);

        UPDRAFT_COMPARE(iso(once.next(issued, issued)), "2026-12-31T02:00:00Z");
        UPDRAFT_COMPARE(iso(once.slot(utc("2026-12-31T02:29:00Z"), issued)), "2026-12-31T02:00:00Z");
        UPDRAFT_COMPARE(iso(once.slot(utc("2026-12-31T02:30:00Z"), issued)), "-");
        UPDRAFT_COMPARE(iso(once.over()), "2026-12-31T15:30:00Z");
        UPDRAFT_COMPARE(once.describe(), "Once, 2026-12-31 at 03:00");
        UPDRAFT_COMPARE(schedule.describe(), "Every hour");
    }

    static std::string rule(const std::string& text, const char* from = "2026-12-20",
                            const char* until = "2027-12-20T00:00:00Z")
    {
        return R"({"name":"a","kind":"rule","rule":")" + text + R"(","from":")" + from +
               R"(","window_minutes":60,"until":")" + until + "\"}";
    }

    void aScheduleInWordsTravels()
    {
        const TimePoint issued = utc("2026-12-20T12:00:00Z");
        const TaskSchedule schedule = read(rule("every other Friday at 09:00 and 17:00"), issued);

        REQUIRE(read(TaskSchedule::toJson(schedule).dump(), issued) == schedule);
        REQUIRE(!(read(rule("every other Friday at 09:00 and 17:00", "2026-12-27"), issued) == schedule));
        UPDRAFT_COMPARE(schedule.describe(), "Every other Friday at 09:00 and 17:00, counted from 2026-12-20");
        UPDRAFT_COMPARE(read(rule("every Friday at 09:00"), issued).describe(), "Every Friday at 09:00");

        std::string why;
        const Command command = task("cmd-1", schedule, issued);
        const auto back = CommandCodec::decode(CommandCodec::encode(command), &why);

        REQUIRE_MESSAGE(back, why);
        REQUIRE((back->schedule && *back->schedule == schedule));

        for (
            const std::string& bad :
            {
                rule("every Friday"), rule(" every Friday at 09:00"), rule("every Friday at 09:00", "2025-12-01"),
                rule("every Friday at 09:00", "2026-02-30"), rule("every Friday at 09:00", "26-12-20"),
                rule("every Friday at 09:00", "2026-12-20", "2028-12-20T00:00:00Z"),
                rule("the 1st of March at 09:00", "2026-12-20", "2027-01-20T00:00:00Z"),
                rule("every day at 09:00 and 09:14"), rule("every day at 00:00 and 23:50"),
                rule("every day at 1am,2am,3am,4am,5am,6am,7am,8am,9am,10am,11am,noon,1pm"),
                rule("every day at 09:00; the 7th at 09:05"),
                std::string(
                    R"({"name":"a","kind":"rule","rule":"every day at 09:00","from":"2026-12-20","at":"03:00","until":"2027-03-01T00:00:00Z"})"),
                std::string(R"({"name":"a","kind":"rule","rule":"every day at 09:00","until":"2027-03-01T00:00:00Z"})"),
                std::string(
                    R"({"name":"a","kind":"daily","at":"03:00","rule":"every day at 09:00","until":"2027-03-01T00:00:00Z"})"),
                std::string(
                    R"({"name":"a","kind":"every","minutes":60,"from":"2026-12-20","until":"2027-03-01T00:00:00Z"})")
            })
        {
            CHECK_MESSAGE(!refusal(bad, issued).empty(), bad);
        }

        TaskSchedule none;
        none.name = "a";
        none.kind = TaskSchedule::Kind::Rule;
        none.until = issued + hours(48);

        REQUIRE(!none.problem(issued).empty()); // the words were never read
    }

    void aScheduleInWordsKeepsItsSlots()
    {
        const TimePoint issued = utc("2026-12-20T12:00:00Z");
        const TaskSchedule schedule = read(rule("every weekday at 09:00 and 17:00"), issued);
        std::string all;

        for (const TimePoint t : schedule.upcoming(issued, issued, 3))
        {
            all += iso(t) + " ";
        }

        UPDRAFT_COMPARE(all, "2026-12-21T08:00:00Z 2026-12-21T16:00:00Z 2026-12-22T08:00:00Z ");
        UPDRAFT_COMPARE(iso(schedule.slot(utc("2026-12-21T08:59:59Z"), issued)), "2026-12-21T08:00:00Z");
        UPDRAFT_COMPARE(iso(schedule.slot(utc("2026-12-21T09:00:00Z"), issued)), "-");
        UPDRAFT_COMPARE(iso(schedule.next(utc("2026-12-25T16:00:00Z"), issued)), "2026-12-28T08:00:00Z");
        UPDRAFT_COMPARE(iso(schedule.next(utc("2027-12-19T23:00:00Z"), issued)), "-");

        // one that would have begun before it was signed is not made up for
        UPDRAFT_COMPARE(iso(read(rule("every day at 12:59"), issued).slot(utc("2026-12-20T12:05:00Z"), issued)), "-");

        // the night without 02:00 to 03:00: 02:45 comes after 03:00, and 02:00 is 03:00
        const TaskSchedule night = read(rule("every day at 02:00, 02:45, 03:00 and 03:30"), issued);
        std::string gap;

        for (const TimePoint t : night.upcoming(utc("2027-03-27T12:00:00Z"), issued, 4))
        {
            gap += iso(t) + " ";
        }

        UPDRAFT_COMPARE(gap, "2027-03-28T01:00:00Z 2027-03-28T01:30:00Z 2027-03-28T01:45:00Z 2027-03-29T00:00:00Z ");

        // the night that has them twice: each once
        std::string twice;

        for (const TimePoint t : night.upcoming(utc("2027-10-30T12:00:00Z"), issued, 5))
        {
            twice += iso(t) + " ";
        }

        UPDRAFT_COMPARE(
            twice,
            "2027-10-31T00:00:00Z 2027-10-31T00:45:00Z 2027-10-31T02:00:00Z 2027-10-31T02:30:00Z 2027-11-01T01:00:00Z ");
    }

    void aMachineThatTravelsKeepsItsSchedules()
    {
        const TimePoint issued = utc("2026-12-20T23:30:00Z");
        const std::string edge = rule("December 21 at 00:30", "2026-12-21", "2026-12-21T05:00:00Z");
        std::string kept;
        for (const char* zone : { "Pacific/Kiritimati", "Europe/Berlin", "America/Los_Angeles", "Pacific/Pago_Pago" })
        {
            test::Env::set("TZ", zone);

            TaskBook book;

            if (!kept.empty())
            {
                CHECK_MESSAGE(book.restore(kept), zone);
            }

            UPDRAFT_COMPARE(book.add(task("cmd-1", read(edge, issued), issued), by({ "alex" })), "");

            if (!kept.empty())
            {
                UPDRAFT_COMPARE(book.dump(), kept);
            }

            kept = book.dump();
        }

        test::Env::set("TZ", "Europe/Berlin");
    }

    void aRunHasAnIdOfItsOwn()
    {
        const std::string id = TaskRun::id("cmd-0123456789abcdef", utc("2026-12-31T03:00:00Z"));

        UPDRAFT_COMPARE(id, "cmd-0123456789abcdef.20261231T030000Z");
        UPDRAFT_COMPARE(TaskRun::taskOf(id), "cmd-0123456789abcdef");
        REQUIRE(CommandCodec::validId(TaskRun::id(std::string(TaskRun::kMaxTaskId, 'a'), utc("2026-12-31T03:00:00Z"))));

        for (const char* no : { "cmd-0123456789abcdef", ".20261231T030000Z", "a.20261231X030000Z", "" })
        {
            UPDRAFT_COMPARE(TaskRun::taskOf(no), "");
        }
    }

    void theBookRunsEachSlotOnce()
    {
        const TimePoint issued = utc("2026-12-20T12:00:00Z");
        const TimePoint at2 = utc("2026-12-20T14:10:00Z");
        const TaskSchedule hourly =
            read(R"({"name":"a","kind":"every","minutes":60,"until":"2026-12-20T16:00:00Z"})", issued);
        TaskBook book;

        REQUIRE(book.dump().empty());
        UPDRAFT_COMPARE(book.add(task("cmd-1", hourly, issued), by({ "alex" })), "");
        REQUIRE(!book.due(utc("2026-12-20T12:30:00Z")));

        const ScheduledTask* due = book.due(at2);

        REQUIRE(due);
        UPDRAFT_COMPARE(book.begin("cmd-1", *due->due(at2)), "cmd-1.20261220T140000Z");
        REQUIRE(!book.due(at2));

        TaskBook again; // a restart in the middle of it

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

        for (std::size_t i = 0; i < TaskBook::kMost; ++i)
        {
            UPDRAFT_COMPARE(again.add(task("cmd-" + std::to_string(i), hourly, issued), by({ "alex" })), "");
        }

        UPDRAFT_COMPARE(again.add(task("cmd-more", hourly, issued), by({ "alex" })), "too-many");
    }

    // For whoever sits there: names and times, the soonest first.
    void itSaysWhatIsComing()
    {
        const TimePoint issued = utc("2026-12-20T12:00:00Z");
        const TimePoint now = utc("2026-12-20T13:10:00Z");
        TaskBook book;

        REQUIRE(book.coming(now).empty());

        const auto every = [&](const char* id, const std::string& name, int minutes, const char* until)
        {
            const std::string when = R"({"name":")" + name + R"(","kind":"every","minutes":)" +
                                     std::to_string(minutes) + R"(,"until":")" + until + "\"}";

            UPDRAFT_COMPARE(book.add(task(id, read(when, issued), issued), by({ "alex" })), "");
        };

        every("cmd-1", "Paused", 60, "2026-12-21T12:00:00Z");
        every("cmd-2", "Later", 180, "2026-12-21T12:00:00Z");
        every("cmd-3", "Soon", 60, "2026-12-21T12:00:00Z");
        every("cmd-4", "Over", 60, "2026-12-20T13:05:00Z");
        REQUIRE(book.setPaused("cmd-1", true));

        std::string said;

        for (const auto& c : book.coming(now))
        {
            said += c.name + " " + (c.next ? iso(*c.next) : "-") + "; ";
        }

        UPDRAFT_COMPARE(said, "Soon 2026-12-20T14:00:00Z; Later 2026-12-20T15:00:00Z; Paused -; ");
    }

    void aDamagedBookRunsNothing()
    {
        const TimePoint issued = utc("2026-12-20T12:00:00Z");
        TaskBook book;

        book.add(task("cmd-1",
                      read(R"({"name":"a","kind":"every","minutes":60,"until":"2026-12-20T16:00:00Z"})", issued),
                      issued),
                 by({ "alex" }));

        std::string text = book.dump();

        text.replace(text.find("\"sh\""), 4, "\"xx\"");
        REQUIRE(!book.restore(text));
        REQUIRE(book.all().empty());
        REQUIRE(!book.restore("{"));
    }

    void itRunsOnlyWhileItsApproversMay()
    {
        const TimePoint now = base::Time::now();
        test::TestFleet fleet(now);

        fleet.person("alex", { "command:run-script" }, "Alex");
        fleet.person("sam", { "command:run-script" });

        TaskSchedule schedule;
        schedule.name = "a";
        schedule.kind = TaskSchedule::Kind::Every;
        schedule.until = now + hours(24 * 200);
        TaskBook book;

        book.add(task("cmd-1", schedule, now), by({ "alex" }));

        const ScheduledTask& task = *book.find("cmd-1");
        ApprovedBy who;
        using S = TaskBook::Standing;

        REQUIRE(TaskBook::standing(task, fleet.trust(), "ab12", now, &who) == S::Good);
        UPDRAFT_COMPARE(who.describe(), "Alex");
        REQUIRE(who.keys().size() == 1u);
        REQUIRE(TaskBook::standing(task, Trust(), "ab12", now, &who) == S::Wait);
        REQUIRE(TaskBook::standing(task, fleet.trust(), "ab12", now + hours(24 * 100), &who) ==
                S::Wait); // their certificate ended
        fleet.file.twoPersonActions = { "run-script" };
        REQUIRE(TaskBook::standing(task, fleet.trust(), "ab12", now, &who) == S::Ended);
        fleet.file.twoPersonActions.clear();
        fleet.account("alex").may = { "command:install" };
        REQUIRE(TaskBook::standing(task, fleet.trust(), "ab12", now, &who) == S::Ended);
        fleet.account("alex").may = { "command:run-script" };
        fleet.account("alex").allMachines = false;
        fleet.account("alex").machines = { "ffffffff" };
        REQUIRE(TaskBook::standing(task, fleet.trust(), "ab12ab12", now, &who) == S::Ended);
    }
};

UPDRAFT_CASE(TstTasks, messagesAreCheckedAndTravel)
UPDRAFT_CASE(TstTasks, schedulesAreCheckedAndTravel)
UPDRAFT_CASE(TstTasks, aSlotIsOnTheMachinesOwnClock)
UPDRAFT_CASE(TstTasks, everyAndOnceKeepTheirSlots)
UPDRAFT_CASE(TstTasks, aScheduleInWordsTravels)
UPDRAFT_CASE(TstTasks, aScheduleInWordsKeepsItsSlots)
UPDRAFT_CASE(TstTasks, aMachineThatTravelsKeepsItsSchedules)
UPDRAFT_CASE(TstTasks, aRunHasAnIdOfItsOwn)
UPDRAFT_CASE(TstTasks, theBookRunsEachSlotOnce)
UPDRAFT_CASE(TstTasks, itSaysWhatIsComing)
UPDRAFT_CASE(TstTasks, aDamagedBookRunsNothing)
UPDRAFT_CASE(TstTasks, itRunsOnlyWhileItsApproversMay)
