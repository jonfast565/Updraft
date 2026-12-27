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
    std::vector<std::size_t> v(r.rows.size());
    std::iota(v.begin(), v.end(), std::size_t(0));
    return v;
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
    ResultFile::Options o;
    o.format = f;
    o.grouped = grouped;
    return o;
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
        FakeFleet f;
        f.addMachines(5);
        f.all("cmd-1");

        for (int i = 0; i < 4; ++i)
        {
            f.done("cmd-1", i, 0, "ok\n", {}, i + 1);
        }

        f.done("cmd-1", 4, 3, "bad\n", "why\n", 90);
        f.commands["cmd-1"]
            .results[FakeFleet::id(4)]
            .fields.set("code", "check")
            .set("checks", *Json::parse(R"([{"name":"disk","pass":false},{"name":"up","pass":true}])"));
        Collector c(f.get(), { { "cmd-1" }, std::nullopt, true });
        f.round(c);
        const Report& r = c.report();
        REQUIRE(r.complete());
        const Summary s = r.summary();
        UPDRAFT_COMPARE(s.count(State::Succeeded), 4);
        UPDRAFT_COMPARE(s.count(State::Failed), 1);
        UPDRAFT_COMPARE(s.exitCodes.at(3), 1);
        UPDRAFT_COMPARE(*s.typicalSeconds, std::int64_t(3));
        UPDRAFT_COMPARE(*s.slowestSeconds, std::int64_t(90));
        UPDRAFT_COMPARE(s.slowest, std::string("web005"));
        REQUIRE(s.failedChecks == std::vector<std::string>{ "web005: disk" });
        UPDRAFT_COMPARE(s.progress(), std::string("All 5 finished: 4 succeeded, 1 failed"));
        UPDRAFT_COMPARE(r.exitCode(), 3);
        const auto g = Groups::byOutput(r, everyRow(r), *c.texts());
        REQUIRE(g.size() == 2);
        UPDRAFT_COMPARE(g[0].label, std::string("4 machines printed the same"));
        UPDRAFT_COMPARE(g[1].label, std::string("1 machine printed this, and failed"));
        UPDRAFT_COMPARE(c.texts()->count(), 3); // equal texts are kept once
        const std::string text = written(r, *c.texts(), as(ResultFile::Format::Text, true));
        REQUIRE(Text::contains(text, "web001, web002, web003, web004\nok\n"));
        REQUIRE(Text::contains(text, "bad\n--- stderr ---\nwhy\n"));
        const int asked = f.requests;
        f.round(c);
        REQUIRE_MESSAGE((f.requests - asked == 3), (f.requests - asked)); // output is fetched once
        UPDRAFT_COMPARE(c.texts()->text(rowOf(c.report(), "web005").out, 100), std::string("bad\n"));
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
            FakeFleet f;
            f.addMachines(1);
            f.all("cmd-1");
            f.done("cmd-1", 0, 0, "all is well\n");
            const auto get = [inner = f.get(), &note](const std::string& path, Collector::Reply done)
            {
                inner(path,
                      [done, output = Text::contains(path, "/output?"), &note](int status, const Json& b)
                      {
                          done(status, output ? Json(b)
                                                    .set("sealed", note)
                                                    .set("removed", Json().set("days", 30).set("unfinished", 0))
                                              : b);
                      });
            };

            Collector c(get, { { "cmd-1" }, std::nullopt, true });
            f.round(c);
            CHECK_MESSAGE(rowOf(c.report(), "web001").text == text,
                          (std::string(note) + " " + Row::textName(rowOf(c.report(), "web001").text)));
        }
    }

    // What only the server says, because it opened it or nothing shows what was sent, is marked wherever it goes.
    void theServersWordIsMarked()
    {
        FakeFleet f;
        f.addMachines(3);
        f.all("cmd-1");

        for (int i = 0; i < 2; ++i)
        {
            f.done("cmd-1", i, 0, "{\"free\": 4}\n");
        }

        f.done("cmd-1", 2, 0, "");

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
            const auto get = [inner = f.get(), &how](const std::string& path, Collector::Reply done)
            {
                inner(path,
                      [done, output = Text::contains(path, "/output?"), &how](int status, const Json& b)
                      {
                          done(status, output ? Json(b).set("sealed", how.note) : b);
                      });
            };

            Collector c(get, { { "cmd-1" }, std::nullopt, true });
            f.round(c);
            const Report& r = c.report();
            UPDRAFT_COMPARE(Row::textName(rowOf(r, "web001").text), std::string(how.name));
            REQUIRE((rowOf(r, "web001").text == how.text && rowOf(r, "web001").hasText()));

            if (how.text == Row::Text::ServerPart)
            {
                continue;
            }

            const auto groups = Groups::byOutput(r, { 0, 1 }, *c.texts());
            REQUIRE(groups.size() == 1);
            UPDRAFT_COMPARE(groups[0].label, std::string("2 machines printed the same, as the fleet server says"));
            REQUIRE(ValueTable::of(r, { 0, 1 }, *c.texts()));

            for (const auto format : { ResultFile::Format::Csv, ResultFile::Format::Json })
            {
                REQUIRE(Text::contains(written(r, *c.texts(), as(format)), how.name));
            }

            REQUIRE(
                Text::contains(written(r, *c.texts(), as(ResultFile::Format::Text)), rowOf(r, "web001").textNote()));
        }
    }

    // A machine that did not answer is never done and never a success, and each says why.
    void silenceIsNamedNotCounted()
    {
        FakeFleet f;
        f.addMachines(9);
        f.machines[2].presence = f.machines[8].presence = "Offline";
        f.all("cmd-1");
        f.done("cmd-1", 0, 0, "ok\n");
        f.state("cmd-1", 1, "applied", "started", false);
        f.state("cmd-1", 3, "refused", "no-perl", true);
        f.state("cmd-1", 4, "applied", "paused", false);
        f.state("cmd-1", 5, "applied", "queued", false);
        f.state("cmd-1", 6, "failed", "timeout", true);
        f.state("cmd-1", 8, "applied", "started", false);
        Collector c(f.get(), { { "cmd-1" }, std::nullopt, true });
        f.round(c);
        const auto text = [&](const char* name)
        {
            return rowOf(c.report(), name).stateText();
        };

        REQUIRE(!c.report().complete());
        UPDRAFT_COMPARE(text("web002"), std::string("Running"));
        UPDRAFT_COMPARE(text("web003"), std::string("No answer (offline)"));
        UPDRAFT_COMPARE(text("web004"), std::string("Refused (no-perl)"));
        UPDRAFT_COMPARE(text("web005"), std::string("Paused"));
        UPDRAFT_COMPARE(text("web006"), std::string("Queued"));
        UPDRAFT_COMPARE(text("web007"), std::string("Failed (timeout)"));
        UPDRAFT_COMPARE(text("web008"), std::string("No answer (not yet)"));
        UPDRAFT_COMPARE(text("web009"), std::string("Running"));
        UPDRAFT_COMPARE(c.report().summary().progress(),
                        std::string("3 of 9 finished, 2 running, 1 queued, 1 paused, 2 no answer"));
        UPDRAFT_COMPARE(rowOf(c.report(), "web002").textNote(),
                        std::string("Not finished: its output so far is not included."));
        REQUIRE(
            Text::contains(written(c.report(), *c.texts(), as(ResultFile::Format::Text)), "PARTIAL: 3 of 9 finished"));
        REQUIRE(Text::contains(written(c.report(), *c.texts(), as(ResultFile::Format::Json)), "\"complete\":false"));

        // the command expires: the silent ones are settled, and still not successes; one that is running may still
        // finish
        f.commands["cmd-1"].expired = true;
        f.round(c);
        UPDRAFT_COMPARE(text("web003"), std::string("No answer (offline until the command expired)"));
        UPDRAFT_COMPARE(text("web008"), std::string("No answer (the command expired before it answered)"));
        UPDRAFT_COMPARE(text("web009"), std::string("No answer (it went offline before it finished)"));
        REQUIRE(!rowOf(c.report(), "web002").settled);

        for (const int i : { 1, 4, 5 })
        {
            f.done("cmd-1", i, 0, "ok\n");
        }

        f.round(c);
        REQUIRE(c.report().complete());
        UPDRAFT_COMPARE(c.report().summary().count(State::Succeeded), 4);
        UPDRAFT_COMPARE(c.report().summary().count(State::NoAnswer), 3);
        UPDRAFT_COMPARE(c.report().exitCode(), Report::kFailed);
        f.done("cmd-1", 6, 0, "ok\n");
        f.round(c);
        UPDRAFT_COMPARE(c.report().exitCode(), Report::kNoAnswer);
    }

    void missingOutputIsNeverShownAsEmpty()
    {
        FakeFleet f;
        f.addMachines(6);
        Json& t = f.all("cmd-1").targets;
        (void)t;

        for (int i = 0; i < 6; ++i)
        {
            f.done("cmd-1", i, 0, i == 1 ? "" : "text\n");
        }

        const auto fields = [&](int n) -> Json&
        {
            return f.commands["cmd-1"].results[FakeFleet::id(n)].fields;
        };

        fields(2).set("truncated", true);
        fields(3)
            .set("output_removed", *Json::parse(R"({"at":"2026-12-20T10:00:00Z","reason":"age","days":30})"))
            .set("output_bytes", 0);
        fields(4).set("bytes", 9000);
        fields(5).set("bytes", 9000).set("output_bytes", 0);
        f.commands["cmd-1"].results[FakeFleet::id(5)].out.clear(); // the agent printed something and none of it arrived
        Collector c(f.get(), { { "cmd-1" }, std::nullopt, true });
        f.round(c);
        const auto note = [&](const char* name)
        {
            return rowOf(c.report(), name).textNote();
        };

        UPDRAFT_COMPARE(note("web001"), std::string());
        UPDRAFT_COMPARE(note("web002"), std::string("It printed nothing."));
        REQUIRE(Text::contains(note("web003"), "Cut short"));
        REQUIRE(Text::contains(note("web004"), "removed from the server"));
        UPDRAFT_COMPARE(note("web005"), std::string("Not all of its output reached the server: 5 of 9000 bytes."));
        const auto groups = Groups::byOutput(c.report(), everyRow(c.report()), *c.texts());
        UPDRAFT_COMPARE(note("web006"), std::string("Not all of its output reached the server: 0 of 9000 bytes."));
        // the same text, but whole, cut short and incomplete are three things
        UPDRAFT_COMPARE(groups.size(), std::size_t(6));

        const std::string text = written(c.report(), *c.texts(), as(ResultFile::Format::Text));
        for (const char* say :
             { "[It printed nothing.]", "[Cut short", "[Its output was removed", "[Not all of its output" })
        {
            REQUIRE_MESSAGE(Text::contains(text, say), say);
        }

        const auto doc = Json::parse(written(c.report(), *c.texts(), as(ResultFile::Format::Json)));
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
        FakeFleet f;
        f.addMachines(4);
        f.machines[3].name = "web004.example.com";
        f.all("cmd-1");
        f.done("cmd-1", 0, 0, "host web001 up\nserial=A1 ok  \n\n");
        f.done("cmd-1", 1, 0, "host WEB002 up\nserial=B2 ok\n");
        f.done("cmd-1", 2, 0, "host web003 up\nserial=C3 ok");
        f.done("cmd-1", 3, 0, "host web004 up\nserial=D4 failed\n");
        Collector c(f.get(), { { "cmd-1" }, std::nullopt, true });
        f.round(c);
        const Report& r = c.report();
        const auto count = [&](const IgnoreRules& i)
        {
            return Groups::byOutput(r, everyRow(r), *c.texts(), i).size();
        };

        UPDRAFT_COMPARE(count({}), std::size_t(4));
        UPDRAFT_COMPARE(count({ true, true, {} }), std::size_t(4));
        const IgnoreRules all{ true, true, IgnoreRules::parse(" serial=* ,") };
        REQUIRE(all.values == std::vector<std::string>{ "serial=" });
        const auto g = Groups::byOutput(r, everyRow(r), *c.texts(), all);
        REQUIRE(g.size() == 2);
        UPDRAFT_COMPARE(g[0].rows.size(), std::size_t(3));
        UPDRAFT_COMPARE(
            all.text(),
            std::string(
                "Ignoring trailing blanks, machine names, what follows “serial=”: outputs in one group can differ in that."));
        ResultFile::Options o = as(ResultFile::Format::Text, true);
        o.ignore = all;
        REQUIRE(Text::contains(written(r, *c.texts(), o), "Ignoring trailing blanks")); // it says when it is on
        // a name inside another word is not the name
        UPDRAFT_COMPARE(all.apply("web0019 web001-a xweb001", rowOf(r, "web001")),
                        std::string("web0019 \x01-a xweb001"));
        const auto d = LineDiff::between(c.texts()->text(r.rows[1].out, 1000), c.texts()->text(r.rows[3].out, 1000));
        UPDRAFT_COMPARE(LineDiff::text(d),
                        std::string("-host WEB002 up\n-serial=B2 ok\n+host web004 up\n+serial=D4 failed\n"));
    }

    void differencesStayBounded()
    {
        std::string a;
        std::string b;

        for (int i = 0; i < 30000; ++i)
        {
            a += "a" + std::to_string(i) + "\n";
            b += "b" + std::to_string(i) + "\n";
        }

        const auto begin = std::chrono::steady_clock::now();
        UPDRAFT_COMPARE(LineDiff::between(a, b).size(), std::size_t(60000));
        REQUIRE(std::chrono::steady_clock::now() - begin < std::chrono::seconds(5));
        UPDRAFT_COMPARE(
            LineDiff::text(LineDiff::between("1\n2\n3\n4\n5\n6\n7\n8\n9\n", "1\n2\n3\n4\n5\n6\n7\nx\n9\n"), 1),
            std::string("…\n 7\n-8\n+x\n 9\n"));
        REQUIRE(LineDiff::between("", "").empty());
    }

    void oneValuePerMachineBecomesATable()
    {
        FakeFleet f;
        f.addMachines(3);
        f.all("cmd-1");
        f.done("cmd-1", 0, 0, "14.2\n");
        f.done("cmd-1", 1, 0, "13.0\n");
        f.state("cmd-1", 2, "refused", "busy", true);
        Collector c(f.get(), { { "cmd-1" }, std::nullopt, true });
        f.round(c);
        auto t = ValueTable::of(c.report(), everyRow(c.report()), *c.texts());
        REQUIRE(t);
        REQUIRE(t->columns == std::vector<std::string>{ "Value" });
        UPDRAFT_COMPARE(t->entries.size(),
                        std::size_t(2)); // the one that refused is not in it, and not a blank value either
        FakeFleet g;
        g.addMachines(2);
        g.all("cmd-1");
        g.done("cmd-1", 0, 0, "{\"os\":\"linux\",\"free\":12.5}\n");
        g.done("cmd-1", 1, 0, "{\n \"free\": 3, \"tags\": [\"a\"]}\n");
        Collector d(g.get(), { { "cmd-1" }, std::nullopt, true });
        g.round(d);
        t = ValueTable::of(d.report(), everyRow(d.report()), *d.texts());
        REQUIRE(t);
        REQUIRE(t->columns.size() == 3);
        const auto at = std::ranges::find(t->columns, "tags") - t->columns.begin();
        UPDRAFT_COMPARE(t->entries[0].values[std::size_t(at)], std::string());
        UPDRAFT_COMPARE(t->entries[1].values[std::size_t(at)], std::string("[\"a\"]"));
        g.done("cmd-1", 1, 0, "two\nlines\n");
        Collector e(g.get(), { { "cmd-1" }, std::nullopt, true });
        g.round(e);
        REQUIRE(!ValueTable::of(e.report(), everyRow(e.report()), *e.texts()));
    }

    void csvIsSafeInASpreadsheet()
    {
        for (const char* bad : { "=1+1", "+1", "-1", "@SUM(A1)", "\t=1", "\r=1", "  =cmd|' /C calc'!A0", "|x", "%x" })
        {
            REQUIRE_MESSAGE(ResultFile::csvField(bad).substr(0, 2) == "\"'", bad);
        }

        UPDRAFT_COMPARE(ResultFile::csvField("a \"b\", c"), std::string("\"a \"\"b\"\", c\""));
        FakeFleet f;
        f.addMachines(2);
        f.machines[0].name = "=HYPERLINK(\"http://x\")";
        f.all("cmd-1");
        f.done("cmd-1", 0, 0, "\x1b[2J=1+1,\"x\"\nline two");
        f.done("cmd-1", 1, 1, "plain");
        Collector c(f.get(), { { "cmd-1" }, std::nullopt, true });
        f.round(c);
        const std::string csv = written(c.report(), *c.texts(), as(ResultFile::Format::Csv));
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

        FakeFleet f;
        f.addMachines(1);
        f.pageBytes = 3; // sequences cut by pages
        f.machines[0].name = "we\x1b[1mb";
        f.all("cmd-1");
        f.done("cmd-1", 0, 0, nasty);
        Collector c(f.get(), { { "cmd-1" }, std::nullopt, true });
        f.round(c);

        for (const auto format : { ResultFile::Format::Text, ResultFile::Format::Csv, ResultFile::Format::Json })
        {
            for (const char* bad : { "\x1b", "\xC2\x9B", "\x7F" })
            {
                REQUIRE(!Text::contains(written(c.report(), *c.texts(), as(format)), bad));
            }
        }

        ResultFile::Options raw = as(ResultFile::Format::Text);
        raw.raw = true;
        REQUIRE(Text::contains(written(c.report(), *c.texts(), raw), nasty));
        const auto doc =
            Json::parse(written(c.report(), *c.texts(), as(ResultFile::Format::Json))); // JSON keeps the bytes, escaped
        REQUIRE(doc);
        UPDRAFT_COMPARE((*doc)["format"].asString(), std::string("updraft-results"));
        UPDRAFT_COMPARE((*doc)["version"].asInt(), std::int64_t(1));
        UPDRAFT_COMPARE((*doc)["texts"][(*doc)["machines"][0]["stdout"].asString()].asString(), nasty);
    }

    void installsAreJudgedByHowTheyEnded()
    {
        FakeFleet f;
        f.addMachines(7);

        for (auto& m : f.machines)
        {
            m.product = "acme";
            m.installed = "1.0.0";
        }

        f.machines[5].installed = "2.0.0";
        FakeFleet::Command& cmd = f.all("cmd-1");
        cmd.action = "install";
        cmd.subject = "acme";
        cmd.version = "2.0.0";
        const auto with = [&](int n, const char* install, const char* log)
        {
            f.state("cmd-1", n, "applied", "", false);
            f.commands["cmd-1"].results[FakeFleet::id(n)].fields.set("install", install);
            f.commands["cmd-1"].results[FakeFleet::id(n)].out = log;
        };

        with(0, "succeeded", "Installing\n");
        with(1, "failed", "disk full\n");
        with(2, "rolledback", "health\n");
        with(3, "running", "Inst");

        for (int i = 4; i < 7; ++i)
        {
            f.state("cmd-1", i, "applied", "", true); // logs off: "applied" only says it took the job
        }

        f.extra["/admin/rollout?product=acme&version=2.0.0&after=0"] =
            *Json::parse(R"({"now":"2026-12-20T10:00:00Z","mark":1,"results":[{"machine":")" + FakeFleet::id(4) +
                         R"(","outcome":"failed","code":"health","at":"2026-12-20T10:00:00Z"},)"
                         R"({"machine":")" +
                         FakeFleet::id(6) + R"(","outcome":"succeeded","code":"","at":"2026-12-01T10:00:00Z"}]})");
        Collector c(f.get(), { { "cmd-1" }, std::nullopt, true });
        f.round(c);
        const auto text = [&](const char* name)
        {
            return rowOf(c.report(), name).stateText();
        };

        UPDRAFT_COMPARE(text("web001"), std::string("Succeeded"));
        UPDRAFT_COMPARE(text("web003"), std::string("Failed (rolled back)"));
        UPDRAFT_COMPARE(text("web004"), std::string("Running"));
        UPDRAFT_COMPARE(text("web005"), std::string("Failed (health)"));              // from its reports
        UPDRAFT_COMPARE(text("web006"), std::string("Succeeded (it reports 2.0.0)")); // from its version
        UPDRAFT_COMPARE(text("web007"),
                        std::string("Unconfirmed (taken; it still reports 1.0.0)")); // an older success is not this one
        REQUIRE(!rowOf(c.report(), "web007").settled);
        REQUIRE(Text::contains(rowOf(c.report(), "web005").textNote(), "install_logs is off"));
        REQUIRE(!Groups::outputFirst(c.report()));
        const auto g = Groups::byOutcome(c.report(), everyRow(c.report()));
        const auto hasLabel = [](const Group& x)
        {
            return x.label == "1 machine: Failed (rolled back), on 1.0.0";
        };

        REQUIRE(std::ranges::any_of(g, hasLabel));
        f.commands["cmd-1"].expired = true;
        with(3, "succeeded", "Installed\n");
        f.round(c);
        REQUIRE(c.report().complete());
        UPDRAFT_COMPARE(rowOf(c.report(), "web007").state, State::Unconfirmed);
        UPDRAFT_COMPARE(c.report().summary().count(State::Succeeded), 3);
    }

    // An action this build has never heard of: the summary, and its output if there is some.
    void unknownActionsGetTheSummary()
    {
        FakeFleet f;
        f.addMachines(3);
        f.all("cmd-1").action = "desktop";
        f.state("cmd-1", 0, "applied", "", true);
        f.state("cmd-1", 1, "refused", "desktop-off", true);
        f.done("cmd-1", 2, 0, "did it\n");
        Collector c(f.get(), { { "cmd-1" }, std::nullopt, true });
        f.round(c);
        UPDRAFT_COMPARE(c.report().summary().outcomes(), std::string("2 succeeded, 1 refused"));
        UPDRAFT_COMPARE(c.texts()->text(rowOf(c.report(), "web003").out, 100), std::string("did it\n"));
        UPDRAFT_COMPARE(c.report().title, std::string("desktop"));

        for (const PushKind& k : PushKind::all())
        {
            REQUIRE_MESSAGE(fleet::CommandCodec::actionFromName(k.action), k.action);
        }
    }

    // The rings are the judge's own figures, whatever the rows look like.
    void aStagedRolloutCountsAsItsJudgeDoes()
    {
        FakeFleet f;
        f.addMachines(8);
        f.machines[1].presence = "Offline";
        rollout::Plan p;
        p.id = "rollout-0123456789abcdef";
        p.name = "Fix disks";
        p.created = FakeFleet::at(0);
        p.rings = { *rollout::PlanCodec::ringFromText("50%"), *rollout::PlanCodec::ringFromText("everyone") };
        rollout::CommandChange change;
        change.command.action = fleet::CommandAction::RunScript;
        change.command.script.interpreter = "sh";
        change.command.script.body = "true\n";
        p.command = change;
        std::vector<std::string> first;
        std::vector<std::string> second;

        for (int i = 0; i < 8; ++i)
        {
            (i < 5 ? first : second).push_back(FakeFleet::id(i));
        }

        rollout::ApprovedRing a;
        rollout::ApprovedRing b;
        a.at = b.at = FakeFleet::at(0);

        a.sends =
        {
            {
                "cmd-a",
                first,
                true
            }
        };

        b.sends =
        {
            {
                "cmd-b",
                second,
                true
            }
        };

        p.approvedRings = { a, b };
        Json list = Json::Array{};

        for (const std::string& m : first)
        {
            list.push(m);
        }

        f.commands["cmd-a"].targets = Json().set("machines", list);
        list = Json(Json::Array{});

        for (const std::string& m : second)
        {
            list.push(m);
        }

        f.commands["cmd-b"].targets = Json().set("machines", list);
        f.done("cmd-a", 0, 0, "ok\n");
        f.done("cmd-a", 1, 0, "ok\n"); // finished, offline since: the judge waits for it
        f.done("cmd-a", 2, 1, "no\n");
        f.state("cmd-a", 3, "failed", "cancelled", true);
        f.done("cmd-b", 5, 0, "ok\n");
        f.state("cmd-b", 6, "refused", "scripts-off", true);
        Json results = Json::Array{};

        for (const char* cmd : { "cmd-a", "cmd-b" })
        {
            for (const auto& [m, r] : f.commands[cmd].results)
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
        f.extra[rollout::Evidence::path(p)] = reply;
        Collector c(f.get(), { {}, p, true });
        f.round(c);
        const Report& r = c.report();
        const auto seen = rollout::Evidence::read(p, reply, rollout::Inventory::fromJson(f.machineList()["machines"]));
        REQUIRE(seen);
        const auto v = rollout::Judge::evaluate(p, *seen);
        REQUIRE(r.rings.size() == 2);

        for (std::size_t i = 0; i < 2; ++i)
        {
            UPDRAFT_COMPARE(r.rings[i].healthy, v.rings[i].healthy);
            UPDRAFT_COMPARE(r.rings[i].failed, v.rings[i].failed);
            UPDRAFT_COMPARE(r.rings[i].refused, v.rings[i].refused);
            UPDRAFT_COMPARE(r.rings[i].waiting, v.rings[i].waiting);
            const Summary s = r.summary(int(i)); // and the rows say the same
            UPDRAFT_COMPARE(s.count(State::Succeeded), v.rings[i].healthy);
            UPDRAFT_COMPARE(s.count(State::Failed), v.rings[i].failed);
            UPDRAFT_COMPARE(s.count(State::Refused), v.rings[i].refused);
            UPDRAFT_COMPARE(s.machines - s.count(State::Succeeded) - s.count(State::Failed) - s.count(State::Refused),
                            v.rings[i].waiting);
        }

        UPDRAFT_COMPARE(r.rings[0].waiting, 3);
        UPDRAFT_COMPARE(rowOf(r, "web002").stateText(), std::string("Unconfirmed (waiting: offline)"));
        UPDRAFT_COMPARE(rowOf(r, "web006").ring, 1);
        UPDRAFT_COMPARE(r.title, std::string("Fix disks"));
        REQUIRE(Text::contains(ResultFile::summaryText(r), "3 waiting"));
        REQUIRE(Text::contains(ResultFile::summaryText(r, 1), "Ring 2"));
        REQUIRE(!Text::contains(ResultFile::summaryText(r, 1), "Ring 1"));
    }

    // A version is rolled out by percentage: whoever is silent has no name here, and is waited for all the same.
    void aVersionRolloutIsNotCompleteWhileItsJudgeWaits()
    {
        FakeFleet f;
        f.addMachines(10);

        for (auto& m : f.machines)
        {
            m.product = "acme";
            m.installed = "1.0.0";
        }

        for (int i = 0; i < 3; ++i)
        {
            f.machines[std::size_t(i)].installed = "2.0.0";
        }

        rollout::Plan p;
        p.id = "rollout-0123456789abcdef";
        p.name = "acme 2.0.0";
        p.created = FakeFleet::at(0);
        p.version = rollout::VersionChange{ "acme", "2.0.0", "stable", "/x" };
        p.rings = { *rollout::PlanCodec::ringFromText("everyone") };
        rollout::ApprovedRing ring;
        ring.at = FakeFleet::at(0);
        ring.mark = 5;
        p.approvedRings = { ring };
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

            f.extra[rollout::Evidence::path(p)] =
                Json().set("now", "2026-12-20T10:01:00Z").set("mark", 7).set("results", results);
        };

        answers(0);
        Collector none(f.get(), { {}, p, true });
        f.round(none);
        REQUIRE(!none.report().complete());
        UPDRAFT_COMPARE(none.report().exitCode(), Report::kNoAnswer);
        answers(3);
        Collector c(f.get(), { {}, p, true });
        f.round(c);
        const Report& r = c.report();
        UPDRAFT_COMPARE(r.rows.size(), std::size_t(3));
        UPDRAFT_COMPARE(r.rings[0].healthy, 3);
        UPDRAFT_COMPARE(r.rings[0].waiting, 7);
        REQUIRE(!r.complete());
        UPDRAFT_COMPARE(r.exitCode(), Report::kNoAnswer);
        REQUIRE_MESSAGE(Text::contains(r.summary().progress(), "3 of 3 finished"), r.summary().progress());
        REQUIRE_MESSAGE(Text::contains(r.summary().progress(), "7 more waiting"), r.summary().progress());
        REQUIRE(Text::contains(ResultFile::summaryText(r), "PARTIAL"));

        for (auto& m : f.machines)
        {
            m.installed = "2.0.0";
        }

        answers(10);
        f.round(c);
        REQUIRE_MESSAGE(c.report().complete(), c.report().summary().progress());
        UPDRAFT_COMPARE(c.report().exitCode(), 0);

        // over: whoever never came is no longer waited for
        for (std::size_t i = 3; i < 10; ++i)
        {
            f.machines[i].installed = "1.0.0";
        }

        answers(3);
        p.finished = FakeFleet::at(60);
        Collector over(f.get(), { {}, p, true });
        f.round(over);
        REQUIRE(over.report().complete());
    }

    // Until its text is here a row says so; nobody can copy an empty text as what a machine printed.
    void outputOnItsWayIsNotOutput()
    {
        FakeFleet f;
        f.addMachines(20);
        f.all("cmd-1");

        for (int i = 0; i < 20; ++i)
        {
            f.done("cmd-1", i, 0, "out " + std::to_string(i) + "\n");
        }

        Collector c(f.get(), { { "cmd-1" }, std::nullopt, true });
        int fetching = 0;
        c.onChanged = [&]
        {
            for (const Row& r : c.report().rows)
            {
                REQUIRE((!r.hasText() || !r.out.empty()));
                fetching += r.text == Row::Text::Fetching;
            }
        };

        f.round(c);
        REQUIRE(fetching > 20);

        for (const Row& r : c.report().rows)
        {
            UPDRAFT_COMPARE(r.text, Row::Text::Complete);
        }

        Collector brief(f.get(), { { "cmd-1" }, std::nullopt, false }); // without output: said, not shown as empty
        f.round(brief);
        UPDRAFT_COMPARE(brief.report().rows[0].text, Row::Text::NotFetched);
    }

    void oneFailedRequestFailsTheRound()
    {
        const std::vector<std::string> paths{ "/admin/machines", "/admin/commands", "/admin/commands/cmd-1/machines" };
        for (const std::string& bad : paths)
        {
            FakeFleet f;
            f.addMachines(3);
            f.all("cmd-1");
            f.done("cmd-1", 0, 0, "ok\n"); // the only one that answered: without the list it would look like all
            f.failing[bad] = 500;
            Collector c(f.get(), { { "cmd-1" }, std::nullopt, true });
            f.round(c);
            REQUIRE_MESSAGE(!c.report().complete(), bad);
            REQUIRE_MESSAGE(c.report().rows.empty(), bad);
            REQUIRE_MESSAGE(Text::contains(c.problem(), "error (500)"), bad);
            f.failing.clear();
            f.round(c);
            UPDRAFT_COMPARE(c.report().summary().finished, 1);
            UPDRAFT_COMPARE(c.problem(), std::string());
        }

        FakeFleet f; // an output that fails is fetched again
        f.addMachines(1);
        f.all("cmd-1");
        f.done("cmd-1", 0, 0, "ok\n");
        f.failing["/admin/commands/cmd-1/output?machine=" + FakeFleet::id(0) + "&after=0"] = 502;
        Collector c(f.get(), { { "cmd-1" }, std::nullopt, true });
        f.round(c);
        UPDRAFT_COMPARE(c.report().rows[0].text, Row::Text::NotFetched);
        REQUIRE(!c.problem().empty());
        f.failing.clear();
        f.round(c);
        UPDRAFT_COMPARE(c.report().rows[0].text, Row::Text::Complete);
    }

    void aRollbackThatWaitsItsTurnIsNotOver()
    {
        FakeFleet f;
        f.addMachines(2);
        auto& c1 = f.all("cmd-1");
        c1.action = "rollback";
        c1.subject = "acme";
        f.state("cmd-1", 0, "applied", "", false); // taken, its log still to come
        f.state("cmd-1", 1, "applied", "", true);  // logs off: nothing more will come
        Collector c(f.get(), { { "cmd-1" }, std::nullopt, true });
        f.round(c);
        REQUIRE(!rowOf(c.report(), "web001").settled);
        REQUIRE(rowOf(c.report(), "web002").settled);
        UPDRAFT_COMPARE(rowOf(c.report(), "web002").state, State::Unconfirmed);
        f.commands["cmd-1"].results[FakeFleet::id(0)].fields.set("install", "succeeded");
        f.round(c);
        UPDRAFT_COMPARE(rowOf(c.report(), "web001").state, State::Succeeded);
    }

    // Retention answers 200 with "removed" and empty lists.
    void aRemovedCommandIsSaidToBeRemoved()
    {
        FakeFleet f;
        f.addMachines(2);
        f.extra["/admin/commands/cmd-1/machines"] = *Json::parse(
            R"({"ok":true,"removed":{"at":"2026-12-20T10:00:00Z","reason":"age","days":30},"machines":[],"chunks":[]})");
        Collector c(f.get(), { { "cmd-1" }, std::nullopt, true });
        f.round(c);
        REQUIRE(c.refused());
        REQUIRE_MESSAGE(Text::contains(c.problem(), "removed that command"), c.problem());
        REQUIRE(!c.report().complete());
    }

    void aServerThatRestartsIsAskedAgain()
    {
        FakeFleet f;
        f.addMachines(2);
        f.all("cmd-1");
        f.done("cmd-1", 0, 0, "ok\n");
        Collector c(f.get(), { { "cmd-1" }, std::nullopt, true });
        f.round(c);
        UPDRAFT_COMPARE(c.report().summary().finished, 1);
        f.status = 0;
        f.done("cmd-1", 1, 0, "ok\n");
        f.round(c);
        UPDRAFT_COMPARE(c.report().summary().finished, 1); // the last report stands
        REQUIRE(Text::contains(c.problem(), "can't reach"));
        REQUIRE(!c.refused());
        f.status = 500;
        f.round(c);
        UPDRAFT_COMPARE(c.report().summary().finished, 1);
        f.status = 200;
        f.round(c);
        REQUIRE(c.report().complete());
        UPDRAFT_COMPARE(c.problem(), std::string());
        f.status = 401;
        f.round(c);
        REQUIRE(c.refused());
        Collector none(f.get(), { { "cmd-9" }, std::nullopt, true });
        f.status = 200;
        f.round(none);
        REQUIRE(none.refused());
        REQUIRE(Text::contains(none.problem(), "does not have that command"));

        {
            // gone before the answers come
            Collector gone(f.get(), { { "cmd-1" }, std::nullopt, true });
            gone.poll();
        }

        f.run();
    }

    void fiveHundredMachinesStayQuickAndSmall()
    {
        FakeFleet f;
        f.addMachines(500);
        f.all("cmd-1");

        const std::string common(200 * 1024, 'x');
        for (int i = 0; i < 500; ++i)
        {
            f.done("cmd-1", i, i % 50 == 0 ? 1 : 0,
                   (i % 5 == 0 ? std::to_string(i) : std::string("same")) + common + "\n");
        }

#ifndef _WIN32
        rusage before{};
        getrusage(RUSAGE_SELF, &before);
#endif
        const auto begin = std::chrono::steady_clock::now();
        Collector c(f.get(), { { "cmd-1" }, std::nullopt, true });
        f.round(c);
        REQUIRE(c.report().complete());
        REQUIRE_MESSAGE(f.mostOpen <= Collector::kParallel, f.mostOpen);
        const auto g = Groups::byOutput(c.report(), everyRow(c.report()), *c.texts(), { true, true, {} });
        UPDRAFT_COMPARE(g.size(), std::size_t(101));
        UPDRAFT_COMPARE(g[0].rows.size(), std::size_t(400));
        UPDRAFT_COMPARE(c.texts()->count(), 101);
        std::int64_t bytes = 0;
        ResultFile::Options o = as(ResultFile::Format::Csv);
        const auto why = [&bytes](std::string_view s)
        {
            bytes += std::int64_t(s.size());
            return true;
        };

        REQUIRE(ResultFile::write(c.report(), *c.texts(), o, why));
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
        FakeFleet f;
        f.addMachines(1);
        f.all("cmd-1");
        f.done("cmd-1", 0, 0, "secret\n");
        Collector c(f.get(), { { "cmd-1" }, std::nullopt, true });
        f.round(c);
        ::updraft::test::TempDir dir;
        const std::string path = dir.path() + "/r.txt";
        std::string why;
        REQUIRE_MESSAGE(ResultFile::save(path, c.report(), *c.texts(), as(ResultFile::Format::Text), &why), why);
        REQUIRE(Text::contains(*base::Fs::readFile(path, 10000), "secret"));
#ifndef _WIN32
        struct stat st{};
        REQUIRE(::stat(path.c_str(), &st) == 0);
        UPDRAFT_COMPARE(int(st.st_mode & 0777), 0600);
#endif
        REQUIRE(!base::Fs::existsAny(path + ".part"));
        REQUIRE(!ResultFile::save(dir.path() + "/no/such/r.txt", c.report(), *c.texts(), as(ResultFile::Format::Text),
                                  &why));
        REQUIRE(!why.empty());
        // the store reads only what it wrote
        const auto out = [](std::string_view)
        {
            return true;
        };

        REQUIRE(!c.texts()->read("../../etc/hosts", out));
        REQUIRE(c.texts()->contains(c.report().rows[0].out, "SECRET"));
        REQUIRE(!c.texts()->contains(c.report().rows[0].out, "secrets"));
    }

    void answersOfTheWrongShapeAreJustNotKnown()
    {
        Sources s;

        s.commands =
        {
            {
                "cmd-1",
                *Json::parse(
                    R"({"machines":[{"machine":5},{"machine":"abcdef0123456789","outcome":7,"exit_code":"x","checks":{},"bytes":-4},null,"x"],"targets":[],"action":[]})")
            }
        };

        s.machines = *Json::parse(R"([{"id":1},null,{"id":"abcdef0123456789","products":"x","host_groups":[1]}])");
        const Report r = Report::read(s);
        REQUIRE(r.rows.size() == 1);
        UPDRAFT_COMPARE(r.rows[0].state, State::NoAnswer);
        REQUIRE(!r.complete());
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
