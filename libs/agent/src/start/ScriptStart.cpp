#include "ScriptStart.h"

#include "updraft/agent/ScriptThread.h"

#include <utility>

namespace updraft::agent
{

std::unique_ptr<ScriptThread> ScriptStart::make(const PartContext& c)
{
    ScriptThread::Host host;

    host.changed = [&c](const std::string& command, bool paused)
    {
        c.voice.record("info", {},
                       "command " + command +
                           " (run-script): " + (paused ? "paused, with its time limit" : "going again"));
        c.work->paused(command, paused, "started");
    };

    host.ended = [&c](const std::string& command)
    {
        c.work->ended({ command, 0 });
    };

    host.record = [&c](const std::string& level, const std::string& text)
    {
        c.voice.record(level, {}, text);
    };

    return std::make_unique<ScriptThread>(c.config, c.scheduler, *c.told, std::move(host));
}

} // namespace updraft::agent
