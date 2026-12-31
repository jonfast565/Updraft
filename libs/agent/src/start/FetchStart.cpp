#include "FetchStart.h"

#include "updraft/agent/FetchDesk.h"
#include "updraft/agent/FileFetcher.h"
#include "updraft/agent_run/ScriptChunk.h"
#include "updraft/io/HttpClient.h"

#include <utility>

namespace updraft::agent
{

std::unique_ptr<FetchDesk> FetchStart::make(const PartContext& c, io::HttpClient& http)
{
    FetchDesk::Host host;

    host.chunk = [&c](const std::string& command, const ScriptChunk& chunk)
    {
        c.told->output(command, chunk);
    };

    host.started = [&c](const std::string& command)
    {
        c.results.tell(command, "applied", "started");
    };

    host.ended = [&c](const std::string& command, const FileFetcher::Result& result)
    {
        c.work->ended({ command, 0 });
        c.told->endedAs("fetch", command, result.outcome, result.code, result.detail);
    };

    host.record = [&c](const std::string& text)
    {
        c.voice.record("info", {}, text);
    };

    host.log = [&c](const std::string& text)
    {
        c.voice.log("info", {}, text);
    };

    return std::make_unique<FetchDesk>(c.config, c.db, http, c.scheduler, std::move(host));
}

} // namespace updraft::agent
