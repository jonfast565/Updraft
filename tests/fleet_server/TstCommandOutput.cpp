// The relay's side of run-script: output chunks are kept once each, in order, within a cap, and paged with `after`; a
// final result carries exit code and checks and is never replaced by the "started" result arriving late.
#include "../../libs/server_stores/src/CommandQueue.h"
#include "../../libs/server_stores/src/MachineStore.h"
#include "../../libs/server_stores/src/ReportStore.h"
#include "Relay.h"
#include "support/Operator.h"
#include "support/Operators.h"
#include "support/Test.h"
#include "updraft/base/Crypto.h"
#include "updraft/base/Json.h"
#include "updraft/base/Text.h"
#include "updraft/fleet/CommandContext.h"
#include "updraft/fleet/CommandSigner.h"
#include "updraft/fleet/CommandVerifier.h"
#include "updraft/fleet/SentCommand.h"
#include "updraft/fleet/SerialsJson.h"
#include "updraft/fleet/VerifiedCommand.h"
#include "updraft/model/SealedLetter.h"

#include <string>

using updraft::base::Json;
using namespace updraft;

namespace
{

std::string text(const Json& page)
{
    std::string currentText;

    for (const Json& c : page["chunks"].array())
    {
        currentText += c["data"].asString();
    }

    return currentText;
}

}

class TstCommandOutput
{
public:
    void chunksAreKeptOnceInOrderAndPaged()
    {
        Relay relay;

        REQUIRE(relay.init());
        REQUIRE(relay.chunk(2, "err", "two "));
        REQUIRE(relay.chunk(1, "out", "one "));
        REQUIRE(relay.chunk(2, "err", "again")); // a retried chunk: the first copy stays
        REQUIRE(relay.chunk(3, "out", "three"));

        const Json all = relay.page(0);

        UPDRAFT_COMPARE(text(all), std::string("one two three"));
        UPDRAFT_COMPARE(all["chunks"][1]["stream"].asString(), std::string("err"));
        UPDRAFT_COMPARE(all["next"].asInt(), std::int64_t(3));
        REQUIRE(!all["final"].asBool());
        UPDRAFT_COMPARE(text(relay.page(1)), std::string("two three"));
        UPDRAFT_COMPARE(relay.page(3)["chunks"].size(), std::size_t(0));
        UPDRAFT_COMPARE(relay.page(3)["next"].asInt(),
                        std::int64_t(3)); // nothing new: the caller asks again from the same place
        REQUIRE(!relay.q->results().output("cmd-none", Relay::kMachine, 0));
    }

    void malformedChunksAreRefused()
    {
        Relay relay;

        REQUIRE(relay.init());
        REQUIRE(!relay.chunk(0, "out", "x"));
        REQUIRE(!relay.chunk(1, "both", "x"));
        REQUIRE(!relay.chunk(1, "out", std::string(OutputChunks::kMaxChunk + 1, 'x')));

        Json json;

        json.set("type", "command_output")
            .set("machine", "NOT-HEX")
            .set("command", relay.id)
            .set("seq", 1)
            .set("stream", "out")
            .set("data", "x");
        REQUIRE(!relay.q->results().storeOutput(json, "now"));
        UPDRAFT_COMPARE(relay.page(0)["chunks"].size(), std::size_t(0));
    }

    void outputPastTheCapIsDropped()
    {
        Relay relay;

        REQUIRE(relay.init());

        const std::string big(OutputChunks::kMaxChunk, 'z');
        std::int64_t seq = 0;

        for (std::int64_t kept = 0; kept + std::int64_t(big.size()) <= OutputChunks::kMaxOutput;
             kept += std::int64_t(big.size()))
        {
            REQUIRE(relay.chunk(++seq, "out", big));
        }

        REQUIRE(relay.chunk(++seq, "out", big)); // taken (no error for the agent), not kept

        const auto sum = relay.db->scalar("SELECT SUM(size) FROM command_output");

        REQUIRE(std::get<std::int64_t>(*sum) <= OutputChunks::kMaxOutput);
        UPDRAFT_COMPARE(relay.page(0)["chunks"].size(), std::size_t(OutputChunks::kMaxChunksPerPage));
        REQUIRE(relay.page(0)["more"].asBool());
    }

    void theFinalResultCarriesChecksAndIsNotReplaced()
    {
        Relay relay;

        REQUIRE(relay.init());

        Json started;

        started.set("type", "command_result")
            .set("machine", Relay::kMachine)
            .set("command", relay.id)
            .set("outcome", "applied")
            .set("code", "started");
        REQUIRE(relay.q->results().storeResult(started, "t1"));
        UPDRAFT_COMPARE(relay.q->list(base::Time::now())["commands"][0]["running"].asInt(), std::int64_t(1));

        Json checks = Json::Array{};

        checks.push(Json().set("name", "ok").set("pass", true));
        checks.push(Json().set("name", "file").set("pass", false));

        Json fin;

        fin.set("type", "command_result")
            .set("machine", Relay::kMachine)
            .set("command", relay.id)
            .set("outcome", "failed")
            .set("code", "check")
            .set("final", true)
            .set("exit_code", 0)
            .set("timed_out", false)
            .set("bytes", 12)
            .set("truncated", true)
            .set("checks", checks);
        REQUIRE(relay.q->results().storeResult(fin, "t2"));
        REQUIRE(relay.q->results().storeResult(started, "t3")); // late retry of the first result

        const Json machines = (*relay.q->results().machines(relay.id))["machines"][0];

        UPDRAFT_COMPARE(machines["outcome"].asString(), std::string("failed"));
        UPDRAFT_COMPARE(machines["code"].asString(), std::string("check"));
        REQUIRE(machines["final"].asBool());
        UPDRAFT_COMPARE(machines["exit_code"].asInt(), std::int64_t(0));
        UPDRAFT_COMPARE(machines["bytes"].asInt(), std::int64_t(12));
        REQUIRE(machines["truncated"].asBool());
        UPDRAFT_COMPARE(machines["checks"].size(), std::size_t(2));
        REQUIRE(!machines["checks"][1]["pass"].asBool());
        REQUIRE(relay.page(0)["final"].asBool());
        REQUIRE(relay.page(0)["truncated"].asBool());

        const Json counts = relay.q->list(base::Time::now())["commands"][0];

        UPDRAFT_COMPARE(counts["running"].asInt(), std::int64_t(0));
        UPDRAFT_COMPARE(counts["failed"].asInt(), std::int64_t(1));
    }

    void reportsRouteOutputToTheQueue()
    {
        Relay relay;

        REQUIRE(relay.init());

        MachineStore machines(*relay.db);
        std::string err;

        REQUIRE(machines.createTables(&err));

        ReportStore store(*relay.db, machines, *relay.q);

        REQUIRE(store.createTables(&err));

        Json reports = Json::Array{};

        reports.push(Json()
                         .set("type", "command_output")
                         .set("machine", Relay::kMachine)
                         .set("command", relay.id)
                         .set("seq", 1)
                         .set("stream", "out")
                         .set("data", "hello\n"));
        UPDRAFT_COMPARE(store.store(reports, base::Time::now()), 1);
        UPDRAFT_COMPARE(text(relay.page(0)), std::string("hello\n"));
    }

    void installLogsAreListedPagedAndEndOnce()
    {
        Relay relay;

        REQUIRE(relay.init());

        const auto log = [&](const std::string& id, const std::string& state, const std::string& at)
        {
            Json json;

            json.set("type", "install_log")
                .set("machine", Relay::kMachine)
                .set("log", id)
                .set("product", "acme")
                .set("version", "2.0.0+b1")
                .set("kind", "update")
                .set("state", state);

            if (state != "running")
            {
                json.set("bytes", 9).set("truncated", false);
            }

            return relay.q->installLogs().storeInstallLog(json, at);
        };

        REQUIRE(log("job-00000000000000a1", "running", "2026-12-20T10:00:00Z"));
        REQUIRE(log("job-00000000000000b2", "running", "2026-12-20T11:00:00Z"));

        Json json;

        json.set("type", "command_output")
            .set("machine", Relay::kMachine)
            .set("command", "job-00000000000000a1")
            .set("seq", 1)
            .set("stream", "out")
            .set("data", "unpacking\n");
        REQUIRE(relay.q->results().storeOutput(json, "t"));

        const Json list = relay.q->installLogs().installs(Relay::kMachine);

        UPDRAFT_COMPARE(list["installs"].size(), std::size_t(2));
        UPDRAFT_COMPARE(list["installs"][0]["log"].asString(), std::string("job-00000000000000b2")); // newest first
        UPDRAFT_COMPARE(list["installs"][1]["output_bytes"].asInt(), std::int64_t(10));

        const auto page = relay.q->installLogs().installOutput(Relay::kMachine, "job-00000000000000a1", 0);

        REQUIRE(page);
        UPDRAFT_COMPARE(text(*page), std::string("unpacking\n"));
        REQUIRE(!(*page)["final"].asBool());
        REQUIRE(log("job-00000000000000a1", "failed", "2026-12-20T10:05:00Z"));
        REQUIRE(log("job-00000000000000a1", "running", "2026-12-20T10:06:00Z")); // a late start does not reopen it
        REQUIRE((*relay.q->installLogs().installOutput(Relay::kMachine, "job-00000000000000a1", 0))["final"].asBool());
        UPDRAFT_COMPARE(relay.q->installLogs().installs(Relay::kMachine)["installs"][1]["state"].asString(),
                        std::string("failed"));
        REQUIRE(!relay.q->installLogs().installOutput(Relay::kMachine, "job-none", 0));
        REQUIRE(!relay.q->installLogs().installOutput("ffffffffffffffff", "job-00000000000000a1",
                                                      0)); // another machine's log is not this one's

        Json bad;

        bad.set("type", "install_log")
            .set("machine", Relay::kMachine)
            .set("log", "job-x")
            .set("product", "acme")
            .set("version", "1")
            .set("kind", "update")
            .set("state", "maybe");
        REQUIRE(!relay.q->installLogs().storeInstallLog(bad, "t"));
    }

    // An install that streams no log (install_logs off, a refusal) must still end the command's output, or --follow
    // waits forever.
    void aResultWithNothingToFollowEndsTheOutput()
    {
        Relay relay;

        REQUIRE(relay.init());

        Json res;

        res.set("type", "command_result")
            .set("machine", Relay::kMachine)
            .set("command", relay.id)
            .set("outcome", "applied")
            .set("code", "");
        REQUIRE(relay.q->results().storeResult(res, "t1"));
        REQUIRE(!relay.page(0)["final"].asBool());
        res.set("final", true);
        REQUIRE(relay.q->results().storeResult(res, "t2"));
        REQUIRE(relay.page(0)["final"].asBool());

        const Json machines = (*relay.q->results().machines(relay.id))["machines"][0];

        REQUIRE(machines["final"].asBool());
        REQUIRE(machines["exit_code"].isNull()); // not a script: no exit code to show

        Relay refused;

        REQUIRE(refused.init());

        Json no;

        no.set("type", "command_result")
            .set("machine", Relay::kMachine)
            .set("command", refused.id)
            .set("outcome", "refused")
            .set("code", "paused");
        REQUIRE(
            refused.q->results().storeResult(no, "t1")); // an older agent sends no final flag: a refusal ends it anyway
        REQUIRE(refused.page(0)["final"].asBool());

        Json held;

        held.set("type", "install_log")
            .set("machine", Relay::kMachine)
            .set("log", "job-00000000000000c3")
            .set("product", "acme")
            .set("version", "3.0.0")
            .set("kind", "update")
            .set("state", "held")
            .set("bytes", 0)
            .set("truncated", false);
        REQUIRE(relay.q->installLogs().storeInstallLog(held, "t3"));
        REQUIRE((*relay.q->installLogs().installOutput(Relay::kMachine, "job-00000000000000c3", 0))["final"].asBool());
    }

    void anInstallPushedByACommandEndsItsOutput()
    {
        Relay relay;

        REQUIRE(relay.init());

        Json started;

        started.set("type", "command_result")
            .set("machine", Relay::kMachine)
            .set("command", relay.id)
            .set("outcome", "applied")
            .set("code", "");
        REQUIRE(relay.q->results().storeResult(started, "t1"));

        Json log;

        log.set("type", "install_log")
            .set("machine", Relay::kMachine)
            .set("log", relay.id)
            .set("product", "acme")
            .set("version", "2.0.0")
            .set("kind", "update")
            .set("state", "running");
        REQUIRE(relay.q->installLogs().storeInstallLog(log, "t1"));
        UPDRAFT_COMPARE((*relay.q->results().machines(relay.id))["machines"][0]["install"].asString(),
                        std::string("running"));
        REQUIRE(!relay.page(0)["final"].asBool());
        log.set("state", "succeeded").set("bytes", 0).set("truncated", true);
        REQUIRE(relay.q->installLogs().storeInstallLog(log, "t2"));
        REQUIRE(relay.page(0)["final"].asBool());
        REQUIRE(relay.page(0)["truncated"].asBool());
        UPDRAFT_COMPARE((*relay.q->results().machines(relay.id))["machines"][0]["install"].asString(),
                        std::string("succeeded"));
    }

    // A paused install (or script) is still under way: not final, counted as running, and it goes on to its real end.
    void pausedWorkIsStillUnderWay()
    {
        Relay relay;

        REQUIRE(relay.init());

        Json started;

        started.set("type", "command_result")
            .set("machine", Relay::kMachine)
            .set("command", relay.id)
            .set("outcome", "applied")
            .set("code", "");
        REQUIRE(relay.q->results().storeResult(started, "t0"));

        Json log;

        log.set("type", "install_log")
            .set("machine", Relay::kMachine)
            .set("log", relay.id)
            .set("product", "acme")
            .set("version", "2.0.0")
            .set("kind", "update")
            .set("state", "running");
        REQUIRE(relay.q->installLogs().storeInstallLog(log, "t1"));
        log.set("state", "paused");
        REQUIRE(relay.q->installLogs().storeInstallLog(log, "t2"));
        UPDRAFT_COMPARE((*relay.q->results().machines(relay.id))["machines"][0]["install"].asString(),
                        std::string("paused"));
        REQUIRE(!relay.page(0)["final"].asBool());
        log.set("state", "running");
        REQUIRE(relay.q->installLogs().storeInstallLog(log, "t3")); // resumed
        UPDRAFT_COMPARE((*relay.q->results().machines(relay.id))["machines"][0]["install"].asString(),
                        std::string("running"));
        log.set("state", "rolledback").set("bytes", 0).set("truncated", false);
        REQUIRE(relay.q->installLogs().storeInstallLog(log, "t4")); // stopped: rolled back, and that is the end
        log.set("state", "paused");
        REQUIRE(relay.q->installLogs().storeInstallLog(log, "t5")); // a late pause does not reopen it
        UPDRAFT_COMPARE((*relay.q->results().machines(relay.id))["machines"][0]["install"].asString(),
                        std::string("rolledback"));
        REQUIRE(relay.page(0)["final"].asBool());

        Relay otherRelay;

        REQUIRE(otherRelay.init());

        Json res;

        res.set("type", "command_result")
            .set("machine", Relay::kMachine)
            .set("command", otherRelay.id)
            .set("outcome", "applied")
            .set("code", "paused");
        REQUIRE(otherRelay.q->results().storeResult(res, "t1"));
        UPDRAFT_COMPARE(otherRelay.q->list(base::Time::now())["commands"][0]["running"].asInt(), std::int64_t(1));
        REQUIRE(!otherRelay.page(0)["final"].asBool());
        res.set("outcome", "failed").set("code", "cancelled").set("final", true);
        REQUIRE(otherRelay.q->results().storeResult(res, "t2"));
        res.set("outcome", "applied").set("code", "paused").set("final", false);
        REQUIRE(otherRelay.q->results().storeResult(res, "t3"));
        UPDRAFT_COMPARE((*otherRelay.q->results().machines(otherRelay.id))["machines"][0]["code"].asString(),
                        std::string("cancelled"));
        UPDRAFT_COMPARE(otherRelay.q->list(base::Time::now())["commands"][0]["failed"].asInt(), std::int64_t(1));
    }

    // What the machines reported for each signed command, and the script as the server keeps it: it can't read it.
    void jobsListWhatMachinesReportedAndTheScriptStaysClosed()
    {
        Relay relay;

        REQUIRE(relay.init());

        const std::string install = relay.add(fleet::CommandAction::Install, 2, "acme", "2.0.0");
        const std::string pause = relay.add(fleet::CommandAction::Pause, 3);
        Json checks = Json::Array{};

        checks.push(Json().set("name", "ok").set("pass", true));

        Json fin;

        fin.set("type", "command_result")
            .set("machine", Relay::kMachine)
            .set("command", relay.id)
            .set("outcome", "failed")
            .set("code", "exit")
            .set("final", true)
            .set("exit_code", 3)
            .set("timed_out", false)
            .set("bytes", 3)
            .set("truncated", false)
            .set("checks", checks);
        REQUIRE(relay.q->results().storeResult(fin, "2026-12-20T10:00:05Z"));
        REQUIRE(relay.chunk(1, "out", "hi\n"));
        REQUIRE(relay.result(install, "applied", false, "2026-12-20T10:00:09Z"));
        REQUIRE(relay.result(pause, "applied", true, "2026-12-20T10:00:10Z")); // pause is not a job

        const Json all = relay.q->jobs({});

        UPDRAFT_COMPARE(all["jobs"].size(), std::size_t(2));

        // newest first
        const Json& install0 = all["jobs"][0];
        const Json& script = all["jobs"][1];

        UPDRAFT_COMPARE(install0["action"].asString(), std::string("install"));
        UPDRAFT_COMPARE(install0["subject"].asString(), std::string("acme"));
        UPDRAFT_COMPARE(install0["version"].asString(), std::string("2.0.0"));
        REQUIRE(install0["interpreter"].isNull());
        UPDRAFT_COMPARE(script["command"].asString(), relay.id);
        UPDRAFT_COMPARE(script["machine"].asString(), Relay::kMachine);
        REQUIRE(script["interpreter"].isNull()); // only its readers know
        UPDRAFT_COMPARE(script["outcome"].asString(), std::string("failed"));
        UPDRAFT_COMPARE(script["exit_code"].asInt(), std::int64_t(3));
        UPDRAFT_COMPARE(script["checks"].size(), std::size_t(1));
        UPDRAFT_COMPARE(script["output_bytes"].asInt(), std::int64_t(3));
        UPDRAFT_COMPARE(script["updated"].asString(), std::string("2026-12-20T10:00:05Z"));
        UPDRAFT_COMPARE(relay.q->jobs({ Relay::kMachine })["jobs"].size(), std::size_t(2));
        UPDRAFT_COMPARE(relay.q->jobs({ "ffffffffffffffff" })["jobs"].size(), std::size_t(0));
        UPDRAFT_COMPARE(relay.q->jobs({ "ffffffffffffffff", Relay::kMachine })["jobs"].size(), std::size_t(2));

        const Json text = *relay.q->script(relay.id);

        REQUIRE((text["script"].isNull() && !text["account"].asString().empty()));
        REQUIRE(SealedLetter::readers(base::Crypto::fromBase64Up(text["sealed"].asString(), 100000).value_or("")) == 2);
        REQUIRE(!base::Text::contains(all.dump() + text.dump() + relay.q->list(base::Time::now()).dump(), "echo hi"));

        std::string none;
        const std::string clear =
            test::Operators::sign(test::Operators::script(9, Relay::kMachine), test::Operator("", {}));

        REQUIRE(base::Text::contains(relay.q->enqueue(clear, base::Time::now(), &none), "encrypted for its machines"));
        REQUIRE((*relay.q->script(install))["script"].isNull()); // an install has no script text
        REQUIRE(!relay.q->script("cmd-none"));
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
