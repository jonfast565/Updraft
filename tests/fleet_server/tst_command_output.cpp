// The relay's side of run-script: output chunks are kept once each, in order, within a cap, and paged with `after`; a
// final result carries exit code and checks and is never replaced by the "started" result arriving late.
#include "CommandQueue.h"
#include "ReportStore.h"
#include "MachineStore.h"

#include "updraft/base/Crypto.h"
#include "updraft/base/Json.h"
#include "updraft/db/Database.h"
#include "updraft/fleet/CommandSigner.h"
#include "Operators.h"
#include "updraft/base/Text.h"
#include "SealedScripts.h"

#include "Test.h"

#include <chrono>
#include <memory>
#include <string>

using updraft::base::Json;
using namespace updraft;

namespace
{

const std::string kMachine = "00112233aabbccdd";

struct Relay
{
    std::unique_ptr<db::Database> db;
    std::unique_ptr<CommandQueue> q;
    std::string id;

    bool init()
    {
        std::string err;
        db = db::Database::open("sqlite://:memory:", &err);

        if (!db)
        {
            return false;
        }

        q = std::make_unique<CommandQueue>(*db);

        if (!q->createTables(&err))
        {
            return false;
        }

        fleet::Command c;
        c.id = "cmd-script";
        c.serial = 1;
        c.issued = base::Time::now() - std::chrono::minutes(1);
        c.expires = base::Time::now() + std::chrono::hours(1);
        c.action = fleet::CommandAction::RunScript;
        c.script.interpreter = "sh";
        c.script.body = "echo hi\n";
        c.machines = { kMachine };
        return q->enqueue(test::SealedScripts::sign(c, test::Operator("", {})), base::Time::now(), &id).empty();
    }

    // Another signed command for kMachine; returns its id.
    std::string add(fleet::CommandAction action, std::int64_t serial, const std::string& product = {},
                    const std::string& version = {}) const
    {
        fleet::Command c;
        c.id = "cmd-" + std::to_string(serial);
        c.serial = serial;
        c.issued = base::Time::now() - std::chrono::minutes(1);
        c.expires = base::Time::now() + std::chrono::hours(1);
        c.action = action;
        c.product = product;
        c.version = version;
        c.machines = { kMachine };
        std::string out;
        q->enqueue(test::SealedScripts::sign(c, test::Operator("", {})), base::Time::now(), &out);
        return out;
    }

    bool result(const std::string& command, const std::string& outcome, bool final, const std::string& now) const
    {
        Json o;
        o.set("type", "command_result")
            .set("machine", kMachine)
            .set("command", command)
            .set("outcome", outcome)
            .set("code", final ? "" : "started");
        return q->storeResult(o, now);
    }

    bool chunk(std::int64_t seq, const std::string& stream, const std::string& data) const
    {
        Json o;
        o.set("type", "command_output")
            .set("machine", kMachine)
            .set("command", id)
            .set("seq", seq)
            .set("stream", stream)
            .set("data", data);
        return q->storeOutput(o, "2026-12-20T10:00:00Z");
    }

    Json page(std::int64_t after) const { return *q->output(id, kMachine, after); }
};

std::string text(const Json& page)
{
    std::string s;

    for (const Json& c : page["chunks"].array())
    {
        s += c["data"].asString();
    }

    return s;
}

} // namespace

class TstCommandOutput
{
public:
    void chunksAreKeptOnceInOrderAndPaged()
    {
        Relay r;
        REQUIRE(r.init());
        REQUIRE(r.chunk(2, "err", "two "));
        REQUIRE(r.chunk(1, "out", "one "));
        REQUIRE(r.chunk(2, "err", "again")); // a retried chunk: the first copy stays
        REQUIRE(r.chunk(3, "out", "three"));
        const Json all = r.page(0);
        UPDRAFT_COMPARE(text(all), std::string("one two three"));
        UPDRAFT_COMPARE(all["chunks"][1]["stream"].asString(), std::string("err"));
        UPDRAFT_COMPARE(all["next"].asInt(), std::int64_t(3));
        REQUIRE(!all["final"].asBool());
        UPDRAFT_COMPARE(text(r.page(1)), std::string("two three"));
        UPDRAFT_COMPARE(r.page(3)["chunks"].size(), std::size_t(0));
        UPDRAFT_COMPARE(r.page(3)["next"].asInt(),
                        std::int64_t(3)); // nothing new: the caller asks again from the same place
        REQUIRE(!r.q->output("cmd-none", kMachine, 0));
    }

    void malformedChunksAreRefused()
    {
        Relay r;
        REQUIRE(r.init());
        REQUIRE(!r.chunk(0, "out", "x"));
        REQUIRE(!r.chunk(1, "both", "x"));
        REQUIRE(!r.chunk(1, "out", std::string(CommandQueue::kMaxChunk + 1, 'x')));
        Json o;
        o.set("type", "command_output")
            .set("machine", "NOT-HEX")
            .set("command", r.id)
            .set("seq", 1)
            .set("stream", "out")
            .set("data", "x");
        REQUIRE(!r.q->storeOutput(o, "now"));
        UPDRAFT_COMPARE(r.page(0)["chunks"].size(), std::size_t(0));
    }

    void outputPastTheCapIsDropped()
    {
        Relay r;
        REQUIRE(r.init());
        const std::string big(CommandQueue::kMaxChunk, 'z');
        std::int64_t seq = 0;

        for (std::int64_t kept = 0; kept + std::int64_t(big.size()) <= CommandQueue::kMaxOutput;
             kept += std::int64_t(big.size()))
        {
            REQUIRE(r.chunk(++seq, "out", big));
        }

        REQUIRE(r.chunk(++seq, "out", big)); // taken (no error for the agent), not kept
        const auto sum = r.db->scalar("SELECT SUM(size) FROM command_output");
        REQUIRE(std::get<std::int64_t>(*sum) <= CommandQueue::kMaxOutput);
        UPDRAFT_COMPARE(r.page(0)["chunks"].size(), std::size_t(CommandQueue::kMaxChunksPerPage));
        REQUIRE(r.page(0)["more"].asBool());
    }

    void theFinalResultCarriesChecksAndIsNotReplaced()
    {
        Relay r;
        REQUIRE(r.init());
        Json started;
        started.set("type", "command_result")
            .set("machine", kMachine)
            .set("command", r.id)
            .set("outcome", "applied")
            .set("code", "started");
        REQUIRE(r.q->storeResult(started, "t1"));
        UPDRAFT_COMPARE(r.q->list(base::Time::now())["commands"][0]["running"].asInt(), std::int64_t(1));
        Json checks = Json::Array{};
        checks.push(Json().set("name", "ok").set("pass", true));
        checks.push(Json().set("name", "file").set("pass", false));
        Json fin;
        fin.set("type", "command_result")
            .set("machine", kMachine)
            .set("command", r.id)
            .set("outcome", "failed")
            .set("code", "check")
            .set("final", true)
            .set("exit_code", 0)
            .set("timed_out", false)
            .set("bytes", 12)
            .set("truncated", true)
            .set("checks", checks);
        REQUIRE(r.q->storeResult(fin, "t2"));
        REQUIRE(r.q->storeResult(started, "t3")); // late retry of the first result
        const Json m = (*r.q->machines(r.id))["machines"][0];
        UPDRAFT_COMPARE(m["outcome"].asString(), std::string("failed"));
        UPDRAFT_COMPARE(m["code"].asString(), std::string("check"));
        REQUIRE(m["final"].asBool());
        UPDRAFT_COMPARE(m["exit_code"].asInt(), std::int64_t(0));
        UPDRAFT_COMPARE(m["bytes"].asInt(), std::int64_t(12));
        REQUIRE(m["truncated"].asBool());
        UPDRAFT_COMPARE(m["checks"].size(), std::size_t(2));
        REQUIRE(!m["checks"][1]["pass"].asBool());
        REQUIRE(r.page(0)["final"].asBool());
        REQUIRE(r.page(0)["truncated"].asBool());
        const Json counts = r.q->list(base::Time::now())["commands"][0];
        UPDRAFT_COMPARE(counts["running"].asInt(), std::int64_t(0));
        UPDRAFT_COMPARE(counts["failed"].asInt(), std::int64_t(1));
    }

    void reportsRouteOutputToTheQueue()
    {
        Relay r;
        REQUIRE(r.init());
        MachineStore machines(*r.db);
        std::string err;
        REQUIRE(machines.createTables(&err));
        ReportStore store(*r.db, machines, *r.q);
        REQUIRE(store.createTables(&err));
        Json reports = Json::Array{};
        reports.push(Json()
                         .set("type", "command_output")
                         .set("machine", kMachine)
                         .set("command", r.id)
                         .set("seq", 1)
                         .set("stream", "out")
                         .set("data", "hello\n"));
        UPDRAFT_COMPARE(store.store(reports, base::Time::now()), 1);
        UPDRAFT_COMPARE(text(r.page(0)), std::string("hello\n"));
    }

    void installLogsAreListedPagedAndEndOnce()
    {
        Relay r;
        REQUIRE(r.init());
        const auto log = [&](const std::string& id, const std::string& state, const std::string& at)
        {
            Json o;
            o.set("type", "install_log")
                .set("machine", kMachine)
                .set("log", id)
                .set("product", "acme")
                .set("version", "2.0.0+b1")
                .set("kind", "update")
                .set("state", state);

            if (state != "running")
            {
                o.set("bytes", 9).set("truncated", false);
            }

            return r.q->storeInstallLog(o, at);
        };

        REQUIRE(log("job-00000000000000a1", "running", "2026-12-20T10:00:00Z"));
        REQUIRE(log("job-00000000000000b2", "running", "2026-12-20T11:00:00Z"));
        Json c;
        c.set("type", "command_output")
            .set("machine", kMachine)
            .set("command", "job-00000000000000a1")
            .set("seq", 1)
            .set("stream", "out")
            .set("data", "unpacking\n");
        REQUIRE(r.q->storeOutput(c, "t"));
        const Json list = r.q->installs(kMachine);
        UPDRAFT_COMPARE(list["installs"].size(), std::size_t(2));
        UPDRAFT_COMPARE(list["installs"][0]["log"].asString(), std::string("job-00000000000000b2")); // newest first
        UPDRAFT_COMPARE(list["installs"][1]["output_bytes"].asInt(), std::int64_t(10));
        const auto page = r.q->installOutput(kMachine, "job-00000000000000a1", 0);
        REQUIRE(page);
        UPDRAFT_COMPARE(text(*page), std::string("unpacking\n"));
        REQUIRE(!(*page)["final"].asBool());
        REQUIRE(log("job-00000000000000a1", "failed", "2026-12-20T10:05:00Z"));
        REQUIRE(log("job-00000000000000a1", "running", "2026-12-20T10:06:00Z")); // a late start does not reopen it
        REQUIRE((*r.q->installOutput(kMachine, "job-00000000000000a1", 0))["final"].asBool());
        UPDRAFT_COMPARE(r.q->installs(kMachine)["installs"][1]["state"].asString(), std::string("failed"));
        REQUIRE(!r.q->installOutput(kMachine, "job-none", 0));
        REQUIRE(!r.q->installOutput("ffffffffffffffff", "job-00000000000000a1",
                                    0)); // another machine's log is not this one's
        Json bad;
        bad.set("type", "install_log")
            .set("machine", kMachine)
            .set("log", "job-x")
            .set("product", "acme")
            .set("version", "1")
            .set("kind", "update")
            .set("state", "maybe");
        REQUIRE(!r.q->storeInstallLog(bad, "t"));
    }

    // An install that streams no log (install_logs off, a refusal) must still end the command's output, or --follow waits forever.
    void aResultWithNothingToFollowEndsTheOutput()
    {
        Relay r;
        REQUIRE(r.init());
        Json res;
        res.set("type", "command_result")
            .set("machine", kMachine)
            .set("command", r.id)
            .set("outcome", "applied")
            .set("code", "");
        REQUIRE(r.q->storeResult(res, "t1"));
        REQUIRE(!r.page(0)["final"].asBool());
        res.set("final", true);
        REQUIRE(r.q->storeResult(res, "t2"));
        REQUIRE(r.page(0)["final"].asBool());
        const Json m = (*r.q->machines(r.id))["machines"][0];
        REQUIRE(m["final"].asBool());
        REQUIRE(m["exit_code"].isNull()); // not a script: no exit code to show

        Relay refused;
        REQUIRE(refused.init());
        Json no;
        no.set("type", "command_result")
            .set("machine", kMachine)
            .set("command", refused.id)
            .set("outcome", "refused")
            .set("code", "paused");
        REQUIRE(refused.q->storeResult(no, "t1")); // an older agent sends no final flag: a refusal ends it anyway
        REQUIRE(refused.page(0)["final"].asBool());

        Json held;
        held.set("type", "install_log")
            .set("machine", kMachine)
            .set("log", "job-00000000000000c3")
            .set("product", "acme")
            .set("version", "3.0.0")
            .set("kind", "update")
            .set("state", "held")
            .set("bytes", 0)
            .set("truncated", false);
        REQUIRE(r.q->storeInstallLog(held, "t3"));
        REQUIRE((*r.q->installOutput(kMachine, "job-00000000000000c3", 0))["final"].asBool());
    }

    void anInstallPushedByACommandEndsItsOutput()
    {
        Relay r;
        REQUIRE(r.init());
        Json started;
        started.set("type", "command_result")
            .set("machine", kMachine)
            .set("command", r.id)
            .set("outcome", "applied")
            .set("code", "");
        REQUIRE(r.q->storeResult(started, "t1"));
        Json log;
        log.set("type", "install_log")
            .set("machine", kMachine)
            .set("log", r.id)
            .set("product", "acme")
            .set("version", "2.0.0")
            .set("kind", "update")
            .set("state", "running");
        REQUIRE(r.q->storeInstallLog(log, "t1"));
        UPDRAFT_COMPARE((*r.q->machines(r.id))["machines"][0]["install"].asString(), std::string("running"));
        REQUIRE(!r.page(0)["final"].asBool());
        log.set("state", "succeeded").set("bytes", 0).set("truncated", true);
        REQUIRE(r.q->storeInstallLog(log, "t2"));
        REQUIRE(r.page(0)["final"].asBool());
        REQUIRE(r.page(0)["truncated"].asBool());
        UPDRAFT_COMPARE((*r.q->machines(r.id))["machines"][0]["install"].asString(), std::string("succeeded"));
    }

    // A paused install (or script) is still under way: not final, counted as running, and it goes on to its real end.
    void pausedWorkIsStillUnderWay()
    {
        Relay r;
        REQUIRE(r.init());
        Json started;
        started.set("type", "command_result")
            .set("machine", kMachine)
            .set("command", r.id)
            .set("outcome", "applied")
            .set("code", "");
        REQUIRE(r.q->storeResult(started, "t0"));
        Json log;
        log.set("type", "install_log")
            .set("machine", kMachine)
            .set("log", r.id)
            .set("product", "acme")
            .set("version", "2.0.0")
            .set("kind", "update")
            .set("state", "running");
        REQUIRE(r.q->storeInstallLog(log, "t1"));
        log.set("state", "paused");
        REQUIRE(r.q->storeInstallLog(log, "t2"));
        UPDRAFT_COMPARE((*r.q->machines(r.id))["machines"][0]["install"].asString(), std::string("paused"));
        REQUIRE(!r.page(0)["final"].asBool());
        log.set("state", "running");
        REQUIRE(r.q->storeInstallLog(log, "t3")); // resumed
        UPDRAFT_COMPARE((*r.q->machines(r.id))["machines"][0]["install"].asString(), std::string("running"));
        log.set("state", "rolledback").set("bytes", 0).set("truncated", false);
        REQUIRE(r.q->storeInstallLog(log, "t4")); // stopped: rolled back, and that is the end
        log.set("state", "paused");
        REQUIRE(r.q->storeInstallLog(log, "t5")); // a late pause does not reopen it
        UPDRAFT_COMPARE((*r.q->machines(r.id))["machines"][0]["install"].asString(), std::string("rolledback"));
        REQUIRE(r.page(0)["final"].asBool());

        Relay s;
        REQUIRE(s.init());
        Json res;
        res.set("type", "command_result")
            .set("machine", kMachine)
            .set("command", s.id)
            .set("outcome", "applied")
            .set("code", "paused");
        REQUIRE(s.q->storeResult(res, "t1"));
        UPDRAFT_COMPARE(s.q->list(base::Time::now())["commands"][0]["running"].asInt(), std::int64_t(1));
        REQUIRE(!s.page(0)["final"].asBool());
        res.set("outcome", "failed").set("code", "cancelled").set("final", true);
        REQUIRE(s.q->storeResult(res, "t2"));
        res.set("outcome", "applied").set("code", "paused").set("final", false);
        REQUIRE(s.q->storeResult(res, "t3"));
        UPDRAFT_COMPARE((*s.q->machines(s.id))["machines"][0]["code"].asString(), std::string("cancelled"));
        UPDRAFT_COMPARE(s.q->list(base::Time::now())["commands"][0]["failed"].asInt(), std::int64_t(1));
    }

    // What the machines reported for each signed command, and the script as the server keeps it: it can't read it.
    void jobsListWhatMachinesReportedAndTheScriptStaysClosed()
    {
        Relay r;
        REQUIRE(r.init());
        const std::string install = r.add(fleet::CommandAction::Install, 2, "acme", "2.0.0"),
                          pause = r.add(fleet::CommandAction::Pause, 3);
        Json checks = Json::Array{};
        checks.push(Json().set("name", "ok").set("pass", true));
        Json fin;
        fin.set("type", "command_result")
            .set("machine", kMachine)
            .set("command", r.id)
            .set("outcome", "failed")
            .set("code", "exit")
            .set("final", true)
            .set("exit_code", 3)
            .set("timed_out", false)
            .set("bytes", 3)
            .set("truncated", false)
            .set("checks", checks);
        REQUIRE(r.q->storeResult(fin, "2026-12-20T10:00:05Z"));
        REQUIRE(r.chunk(1, "out", "hi\n"));
        REQUIRE(r.result(install, "applied", false, "2026-12-20T10:00:09Z"));
        REQUIRE(r.result(pause, "applied", true, "2026-12-20T10:00:10Z")); // pause is not a job

        const Json all = r.q->jobs("");
        UPDRAFT_COMPARE(all["jobs"].size(), std::size_t(2));
        const Json &install0 = all["jobs"][0], &script = all["jobs"][1]; // newest first
        UPDRAFT_COMPARE(install0["action"].asString(), std::string("install"));
        UPDRAFT_COMPARE(install0["subject"].asString(), std::string("acme"));
        UPDRAFT_COMPARE(install0["version"].asString(), std::string("2.0.0"));
        REQUIRE(install0["interpreter"].isNull());
        UPDRAFT_COMPARE(script["command"].asString(), r.id);
        UPDRAFT_COMPARE(script["machine"].asString(), kMachine);
        REQUIRE(script["interpreter"].isNull()); // only its readers know
        UPDRAFT_COMPARE(script["outcome"].asString(), std::string("failed"));
        UPDRAFT_COMPARE(script["exit_code"].asInt(), std::int64_t(3));
        UPDRAFT_COMPARE(script["checks"].size(), std::size_t(1));
        UPDRAFT_COMPARE(script["output_bytes"].asInt(), std::int64_t(3));
        UPDRAFT_COMPARE(script["updated"].asString(), std::string("2026-12-20T10:00:05Z"));
        UPDRAFT_COMPARE(r.q->jobs(kMachine)["jobs"].size(), std::size_t(2));
        UPDRAFT_COMPARE(r.q->jobs("ffffffffffffffff")["jobs"].size(), std::size_t(0));

        const Json text = *r.q->script(r.id);
        REQUIRE((text["script"].isNull() && !text["account"].asString().empty()));
        REQUIRE(SealedLetter::readers(base::Crypto::fromBase64Up(text["sealed"].asString(), 100000).value_or("")) == 2);
        REQUIRE(!base::Text::contains(all.dump() + text.dump() + r.q->list(base::Time::now()).dump(), "echo hi"));
        std::string none;
        const std::string clear = test::Operators::sign(test::Operators::script(9, kMachine), test::Operator("", {}));
        REQUIRE(base::Text::contains(r.q->enqueue(clear, base::Time::now(), &none), "encrypted for its machines"));
        REQUIRE((*r.q->script(install))["script"].isNull()); // an install has no script text
        REQUIRE(!r.q->script("cmd-none"));
    }
};

UPDRAFT_CASE(TstCommandOutput, chunksAreKeptOnceInOrderAndPaged)
UPDRAFT_CASE(TstCommandOutput, malformedChunksAreRefused)
UPDRAFT_CASE(TstCommandOutput, outputPastTheCapIsDropped)
UPDRAFT_CASE(TstCommandOutput, theFinalResultCarriesChecksAndIsNotReplaced)
UPDRAFT_CASE(TstCommandOutput, reportsRouteOutputToTheQueue)
UPDRAFT_CASE(TstCommandOutput, installLogsAreListedPagedAndEndOnce)
UPDRAFT_CASE(TstCommandOutput, anInstallPushedByACommandEndsItsOutput)
UPDRAFT_CASE(TstCommandOutput, aResultWithNothingToFollowEndsTheOutput)
UPDRAFT_CASE(TstCommandOutput, jobsListWhatMachinesReportedAndTheScriptStaysClosed)
UPDRAFT_CASE(TstCommandOutput, pausedWorkIsStillUnderWay)
