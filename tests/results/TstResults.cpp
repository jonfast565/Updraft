// Combined results: what each machine came to, told apart from what it did not say; equal output grouped; the files to
// take away; and the collector's rounds against a fleet of 500.
#include "FakeFleet.h"
#include "support/TempDir.h"
#include "support/Test.h"
#include "updraft/fleet/CommandCodec.h"
#include "updraft/results/FleetCsv.h"
#include "updraft/results/Group.h"
#include "updraft/results/Groups.h"
#include "updraft/results/LineDiff.h"
#include "updraft/results/PlainText.h"
#include "updraft/results/PushKind.h"
#include "updraft/results/ResultFile.h"
#include "updraft/rollout/Evidence.h"
#include "updraft/rollout/Judge.h"
#include "updraft/rollout/PlanCodec.h"

#ifndef _WIN32
#include <algorithm>
#include <sys/resource.h>
#include <sys/stat.h>
#endif
#include <numeric>

using namespace updraft;
using namespace updraft::results;
using base::Json;
using base::Text;
using test::FakeFleet;
using State = Row::State;

namespace
{

std::vector<std::size_t> everyRow(const Report& r)
{
    std::vector<std::size_t> list(r.rows.size());

    std::iota(list.begin(), list.end(), std::size_t(0));
    return list;
}

const Row& rowOf(const Report& r, const std::string& name)
{
    for (const Row& x : r.rows)
    {
        if (x.name == name)
        {
            return x;
        }
    }

    REQUIRE_MESSAGE(false, name);
    return r.rows[0];
}

std::string written(const Report& r, const TextStore& t, ResultFile::Options o)
{
    std::string out;

    o.generated = "2026-12-21T00:00:00Z";

    const auto why = [&out](std::string_view s)
    {
        out.append(s);
        return true;
    };

    REQUIRE(ResultFile::write(r, t, o, why));
    return out;
}

ResultFile::Options as(ResultFile::Format f, bool grouped = false)
{
    ResultFile::Options options;
    options.format = f;
    options.grouped = grouped;

    return options;
}

}

class TstResults
{
public:
    void fleetListsBecomeCsv()
    {
        const Json machines = *Json::parse(
            R"j([{"id":"aa","label":"=cmd()","presence":"Online","platform":"linux-x64","agent":"1.2.0","host_groups":["lab","qa"],"tags":["x"],"note":"say \"hi\"\u001b[31m",
            "products":[{"product":"acme","installed":"1.2.3"},{"product":"tool","installed":"2.0.0"}],"compliance":{"pass":2,"fail":1,"unknown":0,"excepted":3}},{"id":"bb","products":[{"product":"acme","installed":""}]}])j");

        UPDRAFT_COMPARE(
            FleetCsv::machines(machines),
            std::string(
                "machine,label,hostname,presence,last_seen,platform,agent,host_groups,tags,note,software,pass,fail,unknown,excepted\r\n"
                "\"aa\",\"'=cmd()\",\"\",\"Online\",\"\",\"linux-x64\",\"1.2.0\",\"lab, qa\",\"x\",\"say \"\"hi\"\"\",\"acme 1.2.3, tool 2.0.0\",\"2\",\"1\",\"0\",\"3\"\r\n"
                "\"bb\",\"\",\"\",\"\",\"\",\"\",\"\",\"\",\"\",\"\",\"acme (not installed)\",\"0\",\"0\",\"0\",\"0\"\r\n"));

        const Json rules = *Json::parse(
            R"([{"id":"disk","title":"Disk","pass":1,"fail":1,"unknown":0,"excepted":1,"failing":[{"machine":"aa","label":"A","evidence":"disk.free_gb = 4"}],
            "excepted_machines":[{"machine":"bb","label":"B","evidence":"disk.free_gb = 3","until":"2027-03-01","reason":"+1 disk"}]},{"id":"cpu","title":"CPU","pass":2,"fail":0,"unknown":0,"excepted":0,"failing":[],"excepted_machines":[]}])");

        UPDRAFT_COMPARE(
            FleetCsv::compliance(rules),
            std::string(
                "rule,title,pass,fail,unknown,excepted,result,machine,label,evidence,until,reason\r\n"
                "\"disk\",\"Disk\",\"1\",\"1\",\"0\",\"1\",\"Fail\",\"aa\",\"A\",\"disk.free_gb = 4\",\"\",\"\"\r\n"
                "\"disk\",\"Disk\",\"1\",\"1\",\"0\",\"1\",\"Excepted\",\"bb\",\"B\",\"disk.free_gb = 3\",\"2027-03-01\",\"'+1 disk\"\r\n"
                "\"cpu\",\"CPU\",\"2\",\"0\",\"0\",\"0\",\"\",\"\",\"\",\"\",\"\",\"\"\r\n"));
    }

    void everythingFinishedIsCompleteAndGrouped()
    {
        FakeFleet fleet;

        fleet.addMachines(5);
        fleet.all("cmd-1");

        for (int i = 0; i < 4; ++i)
        {
            fleet.done("cmd-1", i, 0, "ok\n", {}, i + 1);
        }

        fleet.done("cmd-1", 4, 3, "bad\n", "why\n", 90);
        fleet.commands["cmd-1"]
            .results[FakeFleet::id(4)]
            .fields.set("code", "check")
            .set("checks", *Json::parse(R"([{"name":"disk","pass":false},{"name":"up","pass":true}])"));

        Collector collector(fleet.get(), { { "cmd-1" }, std::nullopt, true });

        fleet.round(collector);

        const Report& report = collector.report();

        REQUIRE(report.complete());

        const Summary summary = report.summary();

        UPDRAFT_COMPARE(summary.count(State::Succeeded), 4);
        UPDRAFT_COMPARE(summary.count(State::Failed), 1);
        UPDRAFT_COMPARE(summary.exitCodes.at(3), 1);
        UPDRAFT_COMPARE(*summary.typicalSeconds, std::int64_t(3));
        UPDRAFT_COMPARE(*summary.slowestSeconds, std::int64_t(90));
        UPDRAFT_COMPARE(summary.slowest, std::string("web005"));
        REQUIRE(summary.failedChecks == std::vector<std::string>{ "web005: disk" });
        UPDRAFT_COMPARE(summary.progress(), std::string("All 5 finished: 4 succeeded, 1 failed"));
        UPDRAFT_COMPARE(report.exitCode(), 3);

        const auto found = Groups::byOutput(report, everyRow(report), *collector.texts());

        REQUIRE(found.size() == 2);
        UPDRAFT_COMPARE(found[0].label, std::string("4 machines printed the same"));
        UPDRAFT_COMPARE(found[1].label, std::string("1 machine printed this, and failed"));
        UPDRAFT_COMPARE(collector.texts()->count(), 3); // equal texts are kept once

        const std::string text = written(report, *collector.texts(), as(ResultFile::Format::Text, true));

        REQUIRE(Text::contains(text, "web001, web002, web003, web004\nok\n"));
        REQUIRE(Text::contains(text, "bad\n--- stderr ---\nwhy\n"));

        const int asked = fleet.requests;

        fleet.round(collector);
        REQUIRE_MESSAGE((fleet.requests - asked == 3), (fleet.requests - asked)); // output is fetched once
        UPDRAFT_COMPARE(collector.texts()->text(rowOf(collector.report(), "web005").out, 100), std::string("bad\n"));
    }

    // "I removed some of it" from the server takes no doubt away.
    void removedIsNoExcuse()
    {
        for (const auto& [note, text] :
             std::vector<std::pair<const char*, Row::Text>>
             {
                 { "unproven", Row::Text::Unproven },
                 { "unchecked", Row::Text::Unchecked },
                 { "forged", Row::Text::Forged }
             })
        {
            FakeFleet fleet;

            fleet.addMachines(1);
            fleet.all("cmd-1");
            fleet.done("cmd-1", 0, 0, "all is well\n");

            const auto get = [inner = fleet.get(), &note](const std::string& path, Collector::Reply done)
            {
                auto mark = [done, output = Text::contains(path, "/output?"), &note](int status, const Json& b)
                {
                    done(status,
                         output
                             ? Json(b).set("sealed", note).set("removed", Json().set("days", 30).set("unfinished", 0))
                             : b);
                };

                inner(path, std::move(mark));
            };

            Collector collector(get, { { "cmd-1" }, std::nullopt, true });

            fleet.round(collector);
            CHECK_MESSAGE(rowOf(collector.report(), "web001").text == text,
                          (std::string(note) + " " + Row::textName(rowOf(collector.report(), "web001").text)));
        }
    }

    // What only the server says, because it opened it or nothing shows what was sent, is marked wherever it goes.
    void theServersWordIsMarked()
    {
        FakeFleet fleet;

        fleet.addMachines(3);
        fleet.all("cmd-1");

        for (int i = 0; i < 2; ++i)
        {
            fleet.done("cmd-1", i, 0, "{\"free\": 4}\n");
        }

        fleet.done("cmd-1", 2, 0, "");

        struct How
        {
            const char* note;
            Row::Text text;
            const char* name;
        };

        for (const How& how :
        {
            How
            {
                "server",
                Row::Text::ServerOpened,
                "opened-by-server"
            },
            How
            {
                "unproven",
                Row::Text::Unproven,
                "unproven"
            },
            How
            {
                "server-part",
                Row::Text::ServerPart,
                "opened-by-server-part"
            }
        })
        {
            const auto get = [inner = fleet.get(), &how](const std::string& path, Collector::Reply done)
            {
                auto mark = [done, output = Text::contains(path, "/output?"), &how](int status, const Json& b)
                {
                    done(status, output ? Json(b).set("sealed", how.note) : b);
                };

                inner(path, std::move(mark));
            };

            Collector collector(get, { { "cmd-1" }, std::nullopt, true });

            fleet.round(collector);

            const Report& report = collector.report();

            UPDRAFT_COMPARE(Row::textName(rowOf(report, "web001").text), std::string(how.name));
            REQUIRE((rowOf(report, "web001").text == how.text && rowOf(report, "web001").hasText()));

            if (how.text == Row::Text::ServerPart)
            {
                continue;
            }

            const auto groups = Groups::byOutput(report, { 0, 1 }, *collector.texts());

            REQUIRE(groups.size() == 1);
            UPDRAFT_COMPARE(groups[0].label, std::string("2 machines printed the same, as the fleet server says"));
            REQUIRE(ValueTable::of(report, { 0, 1 }, *collector.texts()));

            for (const auto format : { ResultFile::Format::Csv, ResultFile::Format::Json })
            {
                REQUIRE(Text::contains(written(report, *collector.texts(), as(format)), how.name));
            }

            REQUIRE(Text::contains(written(report, *collector.texts(), as(ResultFile::Format::Text)),
                                   rowOf(report, "web001").textNote()));
        }
    }

    // A machine that did not answer is never done and never a success, and each says why.
    void silenceIsNamedNotCounted()
    {
        FakeFleet fleet;

        fleet.addMachines(9);
        fleet.machines[2].presence = fleet.machines[8].presence = "Offline";
        fleet.all("cmd-1");
        fleet.done("cmd-1", 0, 0, "ok\n");
        fleet.state("cmd-1", 1, "applied", "started", false);
        fleet.state("cmd-1", 3, "refused", "no-perl", true);
        fleet.state("cmd-1", 4, "applied", "paused", false);
        fleet.state("cmd-1", 5, "applied", "queued", false);
        fleet.state("cmd-1", 6, "failed", "timeout", true);
        fleet.state("cmd-1", 8, "applied", "started", false);

        Collector collector(fleet.get(), { { "cmd-1" }, std::nullopt, true });

        fleet.round(collector);

        const auto text = [&](const char* name)
        {
            return rowOf(collector.report(), name).stateText();
        };

        REQUIRE(!collector.report().complete());
        UPDRAFT_COMPARE(text("web002"), std::string("Running"));
        UPDRAFT_COMPARE(text("web003"), std::string("No answer (offline)"));
        UPDRAFT_COMPARE(text("web004"), std::string("Refused (no-perl)"));
        UPDRAFT_COMPARE(text("web005"), std::string("Paused"));
        UPDRAFT_COMPARE(text("web006"), std::string("Queued"));
        UPDRAFT_COMPARE(text("web007"), std::string("Failed (timeout)"));
        UPDRAFT_COMPARE(text("web008"), std::string("No answer (not yet)"));
        UPDRAFT_COMPARE(text("web009"), std::string("Running"));
        UPDRAFT_COMPARE(collector.report().summary().progress(),
                        std::string("3 of 9 finished, 2 running, 1 queued, 1 paused, 2 no answer"));
        UPDRAFT_COMPARE(rowOf(collector.report(), "web002").textNote(),
                        std::string("Not finished: its output so far is not included."));
        REQUIRE(Text::contains(written(collector.report(), *collector.texts(), as(ResultFile::Format::Text)),
                               "PARTIAL: 3 of 9 finished"));
        REQUIRE(Text::contains(written(collector.report(), *collector.texts(), as(ResultFile::Format::Json)),
                               "\"complete\":false"));

        // the command expires: the silent ones are settled, and still not successes; one that is running may still
        // finish
        fleet.commands["cmd-1"].expired = true;
        fleet.round(collector);
        UPDRAFT_COMPARE(text("web003"), std::string("No answer (offline until the command expired)"));
        UPDRAFT_COMPARE(text("web008"), std::string("No answer (the command expired before it answered)"));
        UPDRAFT_COMPARE(text("web009"), std::string("No answer (it went offline before it finished)"));
        REQUIRE(!rowOf(collector.report(), "web002").settled);

        for (const int i : { 1, 4, 5 })
        {
            fleet.done("cmd-1", i, 0, "ok\n");
        }

        fleet.round(collector);
        REQUIRE(collector.report().complete());
        UPDRAFT_COMPARE(collector.report().summary().count(State::Succeeded), 4);
        UPDRAFT_COMPARE(collector.report().summary().count(State::NoAnswer), 3);
        UPDRAFT_COMPARE(collector.report().exitCode(), Report::kFailed);
        fleet.done("cmd-1", 6, 0, "ok\n");
        fleet.round(collector);
        UPDRAFT_COMPARE(collector.report().exitCode(), Report::kNoAnswer);
    }

    void missingOutputIsNeverShownAsEmpty()
    {
        FakeFleet fleet;

        fleet.addMachines(6);

        Json& targets = fleet.all("cmd-1").targets;

        (void)targets;

        for (int i = 0; i < 6; ++i)
        {
            fleet.done("cmd-1", i, 0, i == 1 ? "" : "text\n");
        }

        const auto fields = [&](int n) -> Json&
        {
            return fleet.commands["cmd-1"].results[FakeFleet::id(n)].fields;
        };

        fields(2).set("truncated", true);
        fields(3)
            .set("output_removed", *Json::parse(R"({"at":"2026-12-20T10:00:00Z","reason":"age","days":30})"))
            .set("output_bytes", 0);
        fields(4).set("bytes", 9000);
        fields(5).set("bytes", 9000).set("output_bytes", 0);
        fleet.commands["cmd-1"]
            .results[FakeFleet::id(5)]
            .out.clear(); // the agent printed something and none of it arrived

        Collector collector(fleet.get(), { { "cmd-1" }, std::nullopt, true });

        fleet.round(collector);

        const auto note = [&](const char* name)
        {
            return rowOf(collector.report(), name).textNote();
        };

        UPDRAFT_COMPARE(note("web001"), std::string());
        UPDRAFT_COMPARE(note("web002"), std::string("It printed nothing."));
        REQUIRE(Text::contains(note("web003"), "Cut short"));
        REQUIRE(Text::contains(note("web004"), "removed from the server"));
        UPDRAFT_COMPARE(note("web005"), std::string("Not all of its output reached the server: 5 of 9000 bytes."));

        const auto groups = Groups::byOutput(collector.report(), everyRow(collector.report()), *collector.texts());

        UPDRAFT_COMPARE(note("web006"), std::string("Not all of its output reached the server: 0 of 9000 bytes."));

        // the same text, but whole, cut short and incomplete are three things
        UPDRAFT_COMPARE(groups.size(), std::size_t(6));

        const std::string text = written(collector.report(), *collector.texts(), as(ResultFile::Format::Text));
        for (const char* say :
             { "[It printed nothing.]", "[Cut short", "[Its output was removed", "[Not all of its output" })
        {
            REQUIRE_MESSAGE(Text::contains(text, say), say);
        }

        const auto doc = Json::parse(written(collector.report(), *collector.texts(), as(ResultFile::Format::Json)));

        REQUIRE(doc);

        std::vector<std::string> states;

        for (const Json& m : (*doc)["machines"].array())
        {
            states.push_back(m["output"].asString());
        }

        REQUIRE(states ==
                std::vector<std::string>{ "complete", "empty", "truncated", "removed", "incomplete", "incomplete" });
    }

    void nearlyIdenticalOutputGroupsWhenAsked()
    {
        FakeFleet fleet;

        fleet.addMachines(4);
        fleet.machines[3].name = "web004.example.com";
        fleet.all("cmd-1");
        fleet.done("cmd-1", 0, 0, "host web001 up\nserial=A1 ok  \n\n");
        fleet.done("cmd-1", 1, 0, "host WEB002 up\nserial=B2 ok\n");
        fleet.done("cmd-1", 2, 0, "host web003 up\nserial=C3 ok");
        fleet.done("cmd-1", 3, 0, "host web004 up\nserial=D4 failed\n");

        Collector collector(fleet.get(), { { "cmd-1" }, std::nullopt, true });

        fleet.round(collector);

        const Report& report = collector.report();

        const auto count = [&](const IgnoreRules& i)
        {
            return Groups::byOutput(report, everyRow(report), *collector.texts(), i).size();
        };

        UPDRAFT_COMPARE(count({}), std::size_t(4));
        UPDRAFT_COMPARE(count({ true, true, {} }), std::size_t(4));

        const IgnoreRules all{ true, true, IgnoreRules::parse(" serial=* ,") };

        REQUIRE(all.values == std::vector<std::string>{ "serial=" });

        const auto found = Groups::byOutput(report, everyRow(report), *collector.texts(), all);

        REQUIRE(found.size() == 2);
        UPDRAFT_COMPARE(found[0].rows.size(), std::size_t(3));
        UPDRAFT_COMPARE(
            all.text(),
            std::string(
                "Ignoring trailing blanks, machine names, what follows “serial=”: outputs in one group can differ in that."));

        ResultFile::Options options = as(ResultFile::Format::Text, true);
        options.ignore = all;

        REQUIRE(Text::contains(written(report, *collector.texts(), options),
                               "Ignoring trailing blanks")); // it says when it is on

        // a name inside another word is not the name
        UPDRAFT_COMPARE(all.apply("web0019 web001-a xweb001", rowOf(report, "web001")),
                        std::string("web0019 \x01-a xweb001"));

        const auto between = LineDiff::between(collector.texts()->text(report.rows[1].out, 1000),
                                               collector.texts()->text(report.rows[3].out, 1000));

        UPDRAFT_COMPARE(LineDiff::text(between),
                        std::string("-host WEB002 up\n-serial=B2 ok\n+host web004 up\n+serial=D4 failed\n"));
    }

    void differencesStayBounded()
    {
        std::string text;
        std::string otherText;

        for (int i = 0; i < 30000; ++i)
        {
            text += "a" + std::to_string(i) + "\n";
            otherText += "b" + std::to_string(i) + "\n";
        }

        const auto begin = std::chrono::steady_clock::now();

        UPDRAFT_COMPARE(LineDiff::between(text, otherText).size(), std::size_t(60000));
        REQUIRE(std::chrono::steady_clock::now() - begin < std::chrono::seconds(5));
        UPDRAFT_COMPARE(
            LineDiff::text(LineDiff::between("1\n2\n3\n4\n5\n6\n7\n8\n9\n", "1\n2\n3\n4\n5\n6\n7\nx\n9\n"), 1),
            std::string("…\n 7\n-8\n+x\n 9\n"));
        REQUIRE(LineDiff::between("", "").empty());
    }

    void oneValuePerMachineBecomesATable()
    {
        FakeFleet fleet;

        fleet.addMachines(3);
        fleet.all("cmd-1");
        fleet.done("cmd-1", 0, 0, "14.2\n");
        fleet.done("cmd-1", 1, 0, "13.0\n");
        fleet.state("cmd-1", 2, "refused", "busy", true);

        Collector collector(fleet.get(), { { "cmd-1" }, std::nullopt, true });

        fleet.round(collector);

        auto table = ValueTable::of(collector.report(), everyRow(collector.report()), *collector.texts());

        REQUIRE(table);
        REQUIRE(table->columns == std::vector<std::string>{ "Value" });
        UPDRAFT_COMPARE(table->entries.size(),
                        std::size_t(2)); // the one that refused is not in it, and not a blank value either

        FakeFleet fakeFleet;

        fakeFleet.addMachines(2);
        fakeFleet.all("cmd-1");
        fakeFleet.done("cmd-1", 0, 0, "{\"os\":\"linux\",\"free\":12.5}\n");
        fakeFleet.done("cmd-1", 1, 0, "{\n \"free\": 3, \"tags\": [\"a\"]}\n");

        Collector currentCollector(fakeFleet.get(), { { "cmd-1" }, std::nullopt, true });

        fakeFleet.round(currentCollector);
        table =
            ValueTable::of(currentCollector.report(), everyRow(currentCollector.report()), *currentCollector.texts());
        REQUIRE(table);
        REQUIRE(table->columns.size() == 3);

        const auto at = std::ranges::find(table->columns, "tags") - table->columns.begin();

        UPDRAFT_COMPARE(table->entries[0].values[std::size_t(at)], std::string());
        UPDRAFT_COMPARE(table->entries[1].values[std::size_t(at)], std::string("[\"a\"]"));
        fakeFleet.done("cmd-1", 1, 0, "two\nlines\n");

        Collector otherCollector(fakeFleet.get(), { { "cmd-1" }, std::nullopt, true });

        fakeFleet.round(otherCollector);
        REQUIRE(!ValueTable::of(otherCollector.report(), everyRow(otherCollector.report()), *otherCollector.texts()));
    }

    void csvIsSafeInASpreadsheet()
    {
        for (const char* bad : { "=1+1", "+1", "-1", "@SUM(A1)", "\t=1", "\r=1", "  =cmd|' /C calc'!A0", "|x", "%x" })
        {
            REQUIRE_MESSAGE(ResultFile::csvField(bad).substr(0, 2) == "\"'", bad);
        }

        UPDRAFT_COMPARE(ResultFile::csvField("a \"b\", c"), std::string("\"a \"\"b\"\", c\""));

        FakeFleet fleet;

        fleet.addMachines(2);
        fleet.machines[0].name = "=HYPERLINK(\"http://x\")";
        fleet.all("cmd-1");
        fleet.done("cmd-1", 0, 0, "\x1b[2J=1+1,\"x\"\nline two");
        fleet.done("cmd-1", 1, 1, "plain");

        Collector collector(fleet.get(), { { "cmd-1" }, std::nullopt, true });

        fleet.round(collector);

        const std::string csv = written(collector.report(), *collector.texts(), as(ResultFile::Format::Csv));

        REQUIRE(Text::contains(csv, "\"'=HYPERLINK(\"\"http://x\"\")\""));
        REQUIRE(Text::contains(csv, ",\"'=1+1,\"\"x\"\"\nline two\",")); // seen for what it is once the escape is gone
        REQUIRE(Text::contains(csv, "\"plain\","));

        std::size_t rows = 0;

        for (std::size_t at = csv.find("\r\n"); at != std::string::npos; at = csv.find("\r\n", at + 2))
        {
            ++rows;
        }

        UPDRAFT_COMPARE(rows, std::size_t(3));
    }

    void controlSequencesDoNotReachTheTerminal()
    {
        const std::string nasty = "a\x1b[31mred\x1b[0m\x1b]0;title\x07\x1b]8;;http://x\x1b\\link\x1b(B\xC2\x9B"
                                  "2Jb\x08\x7F\r\nc\rd\x1bPq\x1b\\\xE2\x80\xAE"
                                  "e\tf\n";

        UPDRAFT_COMPARE(PlainText::clean(nasty), std::string("aredlinkb\nc\nde\tf\n"));

        for (const char* cut : { "x\x1b", "x\x1b[", "x\x1b]0;t", "x\xC2", "x\x1b(" })
        {
            REQUIRE_MESSAGE(PlainText::clean(cut).find('\x1b') == std::string::npos, cut);
        }

        FakeFleet fleet;

        fleet.addMachines(1);
        fleet.pageBytes = 3; // sequences cut by pages
        fleet.machines[0].name = "we\x1b[1mb";
        fleet.all("cmd-1");
        fleet.done("cmd-1", 0, 0, nasty);

        Collector collector(fleet.get(), { { "cmd-1" }, std::nullopt, true });

        fleet.round(collector);

        for (const auto format : { ResultFile::Format::Text, ResultFile::Format::Csv, ResultFile::Format::Json })
        {
            for (const char* bad : { "\x1b", "\xC2\x9B", "\x7F" })
            {
                REQUIRE(!Text::contains(written(collector.report(), *collector.texts(), as(format)), bad));
            }
        }

        ResultFile::Options raw = as(ResultFile::Format::Text);
        raw.raw = true;

        REQUIRE(Text::contains(written(collector.report(), *collector.texts(), raw), nasty));

        const auto doc = Json::parse(written(collector.report(), *collector.texts(),
                                             as(ResultFile::Format::Json))); // JSON keeps the bytes, escaped

        REQUIRE(doc);
        UPDRAFT_COMPARE((*doc)["format"].asString(), std::string("updraft-results"));
        UPDRAFT_COMPARE((*doc)["version"].asInt(), std::int64_t(1));
        UPDRAFT_COMPARE((*doc)["texts"][(*doc)["machines"][0]["stdout"].asString()].asString(), nasty);
    }

    void installsAreJudgedByHowTheyEnded()
    {
        FakeFleet fleet;

        fleet.addMachines(7);

        for (auto& m : fleet.machines)
        {
            m.product = "acme";
            m.installed = "1.0.0";
        }

        fleet.machines[5].installed = "2.0.0";

        FakeFleet::Command& cmd = fleet.all("cmd-1");
        cmd.action = "install";
        cmd.subject = "acme";
        cmd.version = "2.0.0";

        const auto with = [&](int n, const char* install, const char* log)
        {
            fleet.state("cmd-1", n, "applied", "", false);
            fleet.commands["cmd-1"].results[FakeFleet::id(n)].fields.set("install", install);
            fleet.commands["cmd-1"].results[FakeFleet::id(n)].out = log;
        };

        with(0, "succeeded", "Installing\n");
        with(1, "failed", "disk full\n");
        with(2, "rolledback", "health\n");
        with(3, "running", "Inst");

        for (int i = 4; i < 7; ++i)
        {
            fleet.state("cmd-1", i, "applied", "", true); // logs off: "applied" only says it took the job
        }

        fleet.extra["/admin/rollout?product=acme&version=2.0.0&after=0"] =
            *Json::parse(R"({"now":"2026-12-20T10:00:00Z","mark":1,"results":[{"machine":")" + FakeFleet::id(4) +
                         R"(","outcome":"failed","code":"health","at":"2026-12-20T10:00:00Z"},)"
                         R"({"machine":")" +
                         FakeFleet::id(6) + R"(","outcome":"succeeded","code":"","at":"2026-12-01T10:00:00Z"}]})");

        Collector collector(fleet.get(), { { "cmd-1" }, std::nullopt, true });

        fleet.round(collector);

        const auto text = [&](const char* name)
        {
            return rowOf(collector.report(), name).stateText();
        };

        UPDRAFT_COMPARE(text("web001"), std::string("Succeeded"));
        UPDRAFT_COMPARE(text("web003"), std::string("Failed (rolled back)"));
        UPDRAFT_COMPARE(text("web004"), std::string("Running"));
        UPDRAFT_COMPARE(text("web005"), std::string("Failed (health)"));              // from its reports
        UPDRAFT_COMPARE(text("web006"), std::string("Succeeded (it reports 2.0.0)")); // from its version
        UPDRAFT_COMPARE(text("web007"),
                        std::string("Unconfirmed (taken; it still reports 1.0.0)")); // an older success is not this one
        REQUIRE(!rowOf(collector.report(), "web007").settled);
        REQUIRE(Text::contains(rowOf(collector.report(), "web005").textNote(), "install_logs is off"));
        REQUIRE(!Groups::outputFirst(collector.report()));

        const auto found = Groups::byOutcome(collector.report(), everyRow(collector.report()));

        const auto hasLabel = [](const Group& x)
        {
            return x.label == "1 machine: Failed (rolled back), on 1.0.0";
        };

        REQUIRE(std::ranges::any_of(found, hasLabel));
        fleet.commands["cmd-1"].expired = true;
        with(3, "succeeded", "Installed\n");
        fleet.round(collector);
        REQUIRE(collector.report().complete());
        UPDRAFT_COMPARE(rowOf(collector.report(), "web007").state, State::Unconfirmed);
        UPDRAFT_COMPARE(collector.report().summary().count(State::Succeeded), 3);
    }

    // An action this build has never heard of: the summary, and its output if there is some.
    void unknownActionsGetTheSummary()
    {
        FakeFleet fakeFleet;

        fakeFleet.addMachines(3);
        fakeFleet.all("cmd-1").action = "desktop";
        fakeFleet.state("cmd-1", 0, "applied", "", true);
        fakeFleet.state("cmd-1", 1, "refused", "desktop-off", true);
        fakeFleet.done("cmd-1", 2, 0, "did it\n");

        Collector collector(fakeFleet.get(), { { "cmd-1" }, std::nullopt, true });

        fakeFleet.round(collector);
        UPDRAFT_COMPARE(collector.report().summary().outcomes(), std::string("2 succeeded, 1 refused"));
        UPDRAFT_COMPARE(collector.texts()->text(rowOf(collector.report(), "web003").out, 100), std::string("did it\n"));
        UPDRAFT_COMPARE(collector.report().title, std::string("desktop"));

        for (const PushKind& k : PushKind::all())
        {
            REQUIRE_MESSAGE(fleet::CommandCodec::actionFromName(k.action), k.action);
        }
    }

    // The rings are the judge's own figures, whatever the rows look like.
    void aStagedRolloutCountsAsItsJudgeDoes()
    {
        FakeFleet fakeFleet;

        fakeFleet.addMachines(8);
        fakeFleet.machines[1].presence = "Offline";

        rollout::Plan plan;
        plan.id = "rollout-0123456789abcdef";
        plan.name = "Fix disks";
        plan.created = FakeFleet::at(0);
        plan.rings = { *rollout::PlanCodec::ringFromText("50%"), *rollout::PlanCodec::ringFromText("everyone") };
        rollout::CommandChange change;
        change.command.action = fleet::CommandAction::RunScript;
        change.command.script.interpreter = "sh";
        change.command.script.body = "true\n";
        plan.command = change;
        std::vector<std::string> first;
        std::vector<std::string> second;

        for (int i = 0; i < 8; ++i)
        {
            (i < 5 ? first : second).push_back(FakeFleet::id(i));
        }

        rollout::ApprovedRing ring;
        rollout::ApprovedRing approvedRing;
        ring.at = approvedRing.at = FakeFleet::at(0);

        ring.sends =
        {
            {
                "cmd-a",
                first,
                true
            }
        };

        approvedRing.sends =
        {
            {
                "cmd-b",
                second,
                true
            }
        };

        plan.approvedRings = { ring, approvedRing };

        Json list = Json::Array{};

        for (const std::string& m : first)
        {
            list.push(m);
        }

        fakeFleet.commands["cmd-a"].targets = Json().set("machines", list);
        list = Json(Json::Array{});

        for (const std::string& m : second)
        {
            list.push(m);
        }

        fakeFleet.commands["cmd-b"].targets = Json().set("machines", list);
        fakeFleet.done("cmd-a", 0, 0, "ok\n");
        fakeFleet.done("cmd-a", 1, 0, "ok\n"); // finished, offline since: the judge waits for it
        fakeFleet.done("cmd-a", 2, 1, "no\n");
        fakeFleet.state("cmd-a", 3, "failed", "cancelled", true);
        fakeFleet.done("cmd-b", 5, 0, "ok\n");
        fakeFleet.state("cmd-b", 6, "refused", "scripts-off", true);

        Json results = Json::Array{};

        for (const char* cmd : { "cmd-a", "cmd-b" })
        {
            for (const auto& [m, r] : fakeFleet.commands[cmd].results)
            {
                results.push(Json()
                                 .set("machine", m)
                                 .set("command", cmd)
                                 .set("outcome", r.fields["outcome"])
                                 .set("code", r.fields["code"])
                                 .set("final", r.fields["final"])
                                 .set("at", "2026-12-20T10:00:05Z"));
            }
        }

        const Json reply = Json()
                               .set("now", "2026-12-20T10:01:00Z")
                               .set("mark", 7)
                               .set("results", results)
                               .set("commands", *Json::parse(R"(["cmd-a","cmd-b"])"));

        fakeFleet.extra[rollout::Evidence::path(plan)] = reply;

        Collector collector(fakeFleet.get(), { {}, plan, true });

        fakeFleet.round(collector);

        const Report& report = collector.report();
        const auto seen =
            rollout::Evidence::read(plan, reply, rollout::Inventory::fromJson(fakeFleet.machineList()["machines"]));

        REQUIRE(seen);

        const auto evaluate = rollout::Judge::evaluate(plan, *seen);

        REQUIRE(report.rings.size() == 2);

        for (std::size_t i = 0; i < 2; ++i)
        {
            UPDRAFT_COMPARE(report.rings[i].healthy, evaluate.rings[i].healthy);
            UPDRAFT_COMPARE(report.rings[i].failed, evaluate.rings[i].failed);
            UPDRAFT_COMPARE(report.rings[i].refused, evaluate.rings[i].refused);
            UPDRAFT_COMPARE(report.rings[i].waiting, evaluate.rings[i].waiting);

            const Summary summary = report.summary(int(i)); // and the rows say the same

            UPDRAFT_COMPARE(summary.count(State::Succeeded), evaluate.rings[i].healthy);
            UPDRAFT_COMPARE(summary.count(State::Failed), evaluate.rings[i].failed);
            UPDRAFT_COMPARE(summary.count(State::Refused), evaluate.rings[i].refused);
            UPDRAFT_COMPARE(summary.machines - summary.count(State::Succeeded) - summary.count(State::Failed) -
                                summary.count(State::Refused),
                            evaluate.rings[i].waiting);
        }

        UPDRAFT_COMPARE(report.rings[0].waiting, 3);
        UPDRAFT_COMPARE(rowOf(report, "web002").stateText(), std::string("Unconfirmed (waiting: offline)"));
        UPDRAFT_COMPARE(rowOf(report, "web006").ring, 1);
        UPDRAFT_COMPARE(report.title, std::string("Fix disks"));
        REQUIRE(Text::contains(ResultFile::summaryText(report), "3 waiting"));
        REQUIRE(Text::contains(ResultFile::summaryText(report, 1), "Ring 2"));
        REQUIRE(!Text::contains(ResultFile::summaryText(report, 1), "Ring 1"));
    }

    // A version is rolled out by percentage: whoever is silent has no name here, and is waited for all the same.
    void aVersionRolloutIsNotCompleteWhileItsJudgeWaits()
    {
        FakeFleet fleet;

        fleet.addMachines(10);

        for (auto& m : fleet.machines)
        {
            m.product = "acme";
            m.installed = "1.0.0";
        }

        for (int i = 0; i < 3; ++i)
        {
            fleet.machines[std::size_t(i)].installed = "2.0.0";
        }

        rollout::Plan plan;
        plan.id = "rollout-0123456789abcdef";
        plan.name = "acme 2.0.0";
        plan.created = FakeFleet::at(0);
        plan.version = rollout::VersionChange{ "acme", "2.0.0", "stable", "/x" };
        plan.rings = { *rollout::PlanCodec::ringFromText("everyone") };
        rollout::ApprovedRing ring;
        ring.at = FakeFleet::at(0);
        ring.mark = 5;
        plan.approvedRings = { ring };

        const auto answers = [&](int n)
        {
            Json results = Json::Array{};

            for (int i = 0; i < n; ++i)
            {
                results.push(Json()
                                 .set("machine", FakeFleet::id(i))
                                 .set("first", 10)
                                 .set("outcome", "succeeded")
                                 .set("code", "")
                                 .set("at", "2026-12-20T10:00:05Z"));
            }

            fleet.extra[rollout::Evidence::path(plan)] =
                Json().set("now", "2026-12-20T10:01:00Z").set("mark", 7).set("results", results);
        };

        answers(0);

        Collector none(fleet.get(), { {}, plan, true });

        fleet.round(none);
        REQUIRE(!none.report().complete());
        UPDRAFT_COMPARE(none.report().exitCode(), Report::kNoAnswer);
        answers(3);

        Collector collector(fleet.get(), { {}, plan, true });

        fleet.round(collector);

        const Report& report = collector.report();

        UPDRAFT_COMPARE(report.rows.size(), std::size_t(3));
        UPDRAFT_COMPARE(report.rings[0].healthy, 3);
        UPDRAFT_COMPARE(report.rings[0].waiting, 7);
        REQUIRE(!report.complete());
        UPDRAFT_COMPARE(report.exitCode(), Report::kNoAnswer);
        REQUIRE_MESSAGE(Text::contains(report.summary().progress(), "3 of 3 finished"), report.summary().progress());
        REQUIRE_MESSAGE(Text::contains(report.summary().progress(), "7 more waiting"), report.summary().progress());
        REQUIRE(Text::contains(ResultFile::summaryText(report), "PARTIAL"));

        for (auto& m : fleet.machines)
        {
            m.installed = "2.0.0";
        }

        answers(10);
        fleet.round(collector);
        REQUIRE_MESSAGE(collector.report().complete(), collector.report().summary().progress());
        UPDRAFT_COMPARE(collector.report().exitCode(), 0);

        // over: whoever never came is no longer waited for
        for (std::size_t i = 3; i < 10; ++i)
        {
            fleet.machines[i].installed = "1.0.0";
        }

        answers(3);
        plan.finished = FakeFleet::at(60);

        Collector over(fleet.get(), { {}, plan, true });

        fleet.round(over);
        REQUIRE(over.report().complete());
    }

    // Until its text is here a row says so; nobody can copy an empty text as what a machine printed.
    void outputOnItsWayIsNotOutput()
    {
        FakeFleet fleet;

        fleet.addMachines(20);
        fleet.all("cmd-1");

        for (int i = 0; i < 20; ++i)
        {
            fleet.done("cmd-1", i, 0, "out " + std::to_string(i) + "\n");
        }

        Collector collector(fleet.get(), { { "cmd-1" }, std::nullopt, true });
        int fetching = 0;

        collector.onChanged = [&]
        {
            for (const Row& r : collector.report().rows)
            {
                REQUIRE((!r.hasText() || !r.out.empty()));
                fetching += r.text == Row::Text::Fetching;
            }
        };

        fleet.round(collector);
        REQUIRE(fetching > 20);

        for (const Row& r : collector.report().rows)
        {
            UPDRAFT_COMPARE(r.text, Row::Text::Complete);
        }

        Collector brief(fleet.get(), { { "cmd-1" }, std::nullopt, false }); // without output: said, not shown as empty

        fleet.round(brief);
        UPDRAFT_COMPARE(brief.report().rows[0].text, Row::Text::NotFetched);
    }

    void oneFailedRequestFailsTheRound()
    {
        const std::vector<std::string> paths{ "/admin/machines", "/admin/commands", "/admin/commands/cmd-1/machines" };
        for (const std::string& bad : paths)
        {
            FakeFleet fleet;

            fleet.addMachines(3);
            fleet.all("cmd-1");
            fleet.done("cmd-1", 0, 0, "ok\n"); // the only one that answered: without the list it would look like all
            fleet.failing[bad] = 500;

            Collector collector(fleet.get(), { { "cmd-1" }, std::nullopt, true });

            fleet.round(collector);
            REQUIRE_MESSAGE(!collector.report().complete(), bad);
            REQUIRE_MESSAGE(collector.report().rows.empty(), bad);
            REQUIRE_MESSAGE(Text::contains(collector.problem(), "error (500)"), bad);
            fleet.failing.clear();
            fleet.round(collector);
            UPDRAFT_COMPARE(collector.report().summary().finished, 1);
            UPDRAFT_COMPARE(collector.problem(), std::string());
        }

        FakeFleet fleet; // an output that fails is fetched again

        fleet.addMachines(1);
        fleet.all("cmd-1");
        fleet.done("cmd-1", 0, 0, "ok\n");
        fleet.failing["/admin/commands/cmd-1/output?machine=" + FakeFleet::id(0) + "&after=0"] = 502;

        Collector collector(fleet.get(), { { "cmd-1" }, std::nullopt, true });

        fleet.round(collector);
        UPDRAFT_COMPARE(collector.report().rows[0].text, Row::Text::NotFetched);
        REQUIRE(!collector.problem().empty());
        fleet.failing.clear();
        fleet.round(collector);
        UPDRAFT_COMPARE(collector.report().rows[0].text, Row::Text::Complete);
    }

    void aRollbackThatWaitsItsTurnIsNotOver()
    {
        FakeFleet fleet;

        fleet.addMachines(2);

        auto& c1 = fleet.all("cmd-1");
        c1.action = "rollback";
        c1.subject = "acme";

        fleet.state("cmd-1", 0, "applied", "", false); // taken, its log still to come
        fleet.state("cmd-1", 1, "applied", "", true);  // logs off: nothing more will come

        Collector collector(fleet.get(), { { "cmd-1" }, std::nullopt, true });

        fleet.round(collector);
        REQUIRE(!rowOf(collector.report(), "web001").settled);
        REQUIRE(rowOf(collector.report(), "web002").settled);
        UPDRAFT_COMPARE(rowOf(collector.report(), "web002").state, State::Unconfirmed);
        fleet.commands["cmd-1"].results[FakeFleet::id(0)].fields.set("install", "succeeded");
        fleet.round(collector);
        UPDRAFT_COMPARE(rowOf(collector.report(), "web001").state, State::Succeeded);
    }

    // Retention answers 200 with "removed" and empty lists.
    void aRemovedCommandIsSaidToBeRemoved()
    {
        FakeFleet fleet;

        fleet.addMachines(2);
        fleet.extra["/admin/commands/cmd-1/machines"] = *Json::parse(
            R"({"ok":true,"removed":{"at":"2026-12-20T10:00:00Z","reason":"age","days":30},"machines":[],"chunks":[]})");

        Collector collector(fleet.get(), { { "cmd-1" }, std::nullopt, true });

        fleet.round(collector);
        REQUIRE(collector.refused());
        REQUIRE_MESSAGE(Text::contains(collector.problem(), "removed that command"), collector.problem());
        REQUIRE(!collector.report().complete());
    }

    void aServerThatRestartsIsAskedAgain()
    {
        FakeFleet fleet;

        fleet.addMachines(2);
        fleet.all("cmd-1");
        fleet.done("cmd-1", 0, 0, "ok\n");

        Collector collector(fleet.get(), { { "cmd-1" }, std::nullopt, true });

        fleet.round(collector);
        UPDRAFT_COMPARE(collector.report().summary().finished, 1);
        fleet.status = 0;
        fleet.done("cmd-1", 1, 0, "ok\n");
        fleet.round(collector);
        UPDRAFT_COMPARE(collector.report().summary().finished, 1); // the last report stands
        REQUIRE(Text::contains(collector.problem(), "can't reach"));
        REQUIRE(!collector.refused());
        fleet.status = 500;
        fleet.round(collector);
        UPDRAFT_COMPARE(collector.report().summary().finished, 1);
        fleet.status = 200;
        fleet.round(collector);
        REQUIRE(collector.report().complete());
        UPDRAFT_COMPARE(collector.problem(), std::string());
        fleet.status = 401;
        fleet.round(collector);
        REQUIRE(collector.refused());

        Collector none(fleet.get(), { { "cmd-9" }, std::nullopt, true });

        fleet.status = 200;
        fleet.round(none);
        REQUIRE(none.refused());
        REQUIRE(Text::contains(none.problem(), "does not have that command"));

        {
            // gone before the answers come
            Collector gone(fleet.get(), { { "cmd-1" }, std::nullopt, true });

            gone.poll();
        }

        fleet.run();
    }

    void fiveHundredMachinesStayQuickAndSmall()
    {
        FakeFleet fleet;

        fleet.addMachines(500);
        fleet.all("cmd-1");

        const std::string common(200 * 1024, 'x');
        for (int i = 0; i < 500; ++i)
        {
            fleet.done("cmd-1", i, i % 50 == 0 ? 1 : 0,
                       (i % 5 == 0 ? std::to_string(i) : std::string("same")) + common + "\n");
        }

#ifndef _WIN32
        rusage before{};

        getrusage(RUSAGE_SELF, &before);
#endif

        const auto begin = std::chrono::steady_clock::now();
        Collector collector(fleet.get(), { { "cmd-1" }, std::nullopt, true });

        fleet.round(collector);
        REQUIRE(collector.report().complete());
        REQUIRE_MESSAGE(fleet.mostOpen <= Collector::kParallel, fleet.mostOpen);

        const auto found =
            Groups::byOutput(collector.report(), everyRow(collector.report()), *collector.texts(), { true, true, {} });

        UPDRAFT_COMPARE(found.size(), std::size_t(101));
        UPDRAFT_COMPARE(found[0].rows.size(), std::size_t(400));
        UPDRAFT_COMPARE(collector.texts()->count(), 101);

        std::int64_t bytes = 0;
        ResultFile::Options options = as(ResultFile::Format::Csv);

        const auto why = [&bytes](std::string_view s)
        {
            bytes += std::int64_t(s.size());
            return true;
        };

        REQUIRE(ResultFile::write(collector.report(), *collector.texts(), options, why));
        REQUIRE(bytes > 100'000'000);

        const auto ms =
            std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - begin).count();

        REQUIRE_MESSAGE(ms < 60000, ms);

#ifndef _WIN32
        rusage after{};

        getrusage(RUSAGE_SELF, &after);

#ifdef __APPLE__
        const long grown = (after.ru_maxrss - before.ru_maxrss) / (1024 * 1024);
#else
        const long grown = (after.ru_maxrss - before.ru_maxrss) / 1024;
#endif

        MESSAGE("500 machines, 100 MB of output: " << ms << " ms, " << grown << " MiB more memory");
        REQUIRE_MESSAGE(grown < 60, grown);
#endif
    }

    void aSavedFileIsTheOwnersAlone()
    {
        FakeFleet fleet;

        fleet.addMachines(1);
        fleet.all("cmd-1");
        fleet.done("cmd-1", 0, 0, "secret\n");

        Collector collector(fleet.get(), { { "cmd-1" }, std::nullopt, true });

        fleet.round(collector);

        ::updraft::test::TempDir dir;
        const std::string path = dir.path() + "/r.txt";
        std::string why;

        REQUIRE_MESSAGE(
            ResultFile::save(path, collector.report(), *collector.texts(), as(ResultFile::Format::Text), &why), why);
        REQUIRE(Text::contains(*base::Fs::readFile(path, 10000), "secret"));

#ifndef _WIN32
        struct stat st{};

        REQUIRE(::stat(path.c_str(), &st) == 0);
        UPDRAFT_COMPARE(int(st.st_mode & 0777), 0600);
#endif
        REQUIRE(!base::Fs::existsAny(path + ".part"));
        REQUIRE(!ResultFile::save(dir.path() + "/no/such/r.txt", collector.report(), *collector.texts(),
                                  as(ResultFile::Format::Text), &why));
        REQUIRE(!why.empty());

        // the store reads only what it wrote
        const auto out = [](std::string_view)
        {
            return true;
        };

        REQUIRE(!collector.texts()->read("../../etc/hosts", out));
        REQUIRE(collector.texts()->contains(collector.report().rows[0].out, "SECRET"));
        REQUIRE(!collector.texts()->contains(collector.report().rows[0].out, "secrets"));
    }

    void answersOfTheWrongShapeAreJustNotKnown()
    {
        Sources sources;

        sources.commands =
        {
            {
                "cmd-1",
                *Json::parse(
                    R"({"machines":[{"machine":5},{"machine":"abcdef0123456789","outcome":7,"exit_code":"x","checks":{},"bytes":-4},null,"x"],"targets":[],"action":[]})")
            }
        };

        sources.machines =
            *Json::parse(R"([{"id":1},null,{"id":"abcdef0123456789","products":"x","host_groups":[1]}])");

        const Report report = Report::read(sources);

        REQUIRE(report.rows.size() == 1);
        UPDRAFT_COMPARE(report.rows[0].state, State::NoAnswer);
        REQUIRE(!report.complete());
        REQUIRE(Report::read({}).rows.empty());
        UPDRAFT_COMPARE(Report::read({}).exitCode(), Report::kNoAnswer); // nothing asked is not a success
    }
};

UPDRAFT_CASE(TstResults, fleetListsBecomeCsv)
UPDRAFT_CASE(TstResults, everythingFinishedIsCompleteAndGrouped)
UPDRAFT_CASE(TstResults, theServersWordIsMarked)
UPDRAFT_CASE(TstResults, removedIsNoExcuse)
UPDRAFT_CASE(TstResults, silenceIsNamedNotCounted)
UPDRAFT_CASE(TstResults, missingOutputIsNeverShownAsEmpty)
UPDRAFT_CASE(TstResults, nearlyIdenticalOutputGroupsWhenAsked)
UPDRAFT_CASE(TstResults, differencesStayBounded)
UPDRAFT_CASE(TstResults, oneValuePerMachineBecomesATable)
UPDRAFT_CASE(TstResults, csvIsSafeInASpreadsheet)
UPDRAFT_CASE(TstResults, controlSequencesDoNotReachTheTerminal)
UPDRAFT_CASE(TstResults, installsAreJudgedByHowTheyEnded)
UPDRAFT_CASE(TstResults, unknownActionsGetTheSummary)
UPDRAFT_CASE(TstResults, aStagedRolloutCountsAsItsJudgeDoes)
UPDRAFT_CASE(TstResults, aVersionRolloutIsNotCompleteWhileItsJudgeWaits)
UPDRAFT_CASE(TstResults, outputOnItsWayIsNotOutput)
UPDRAFT_CASE(TstResults, oneFailedRequestFailsTheRound)
UPDRAFT_CASE(TstResults, aRollbackThatWaitsItsTurnIsNotOver)
UPDRAFT_CASE(TstResults, aRemovedCommandIsSaidToBeRemoved)
UPDRAFT_CASE(TstResults, aServerThatRestartsIsAskedAgain)
UPDRAFT_CASE(TstResults, fiveHundredMachinesStayQuickAndSmall)
UPDRAFT_CASE(TstResults, aSavedFileIsTheOwnersAlone)
UPDRAFT_CASE(TstResults, answersOfTheWrongShapeAreJustNotKnown)
