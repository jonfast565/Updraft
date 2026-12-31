#include "updraft/agent/Work.h"

namespace updraft::agent
{

base::Json Work::canDo(bool stop, bool pause, bool resume)
{
    base::Json ops = base::Json::Array{};

    if (stop)
    {
        ops.push("stop");
    }

    if (pause)
    {
        ops.push("pause");
    }

    if (resume)
    {
        ops.push("resume");
    }

    return ops;
}

base::Json Work::entry(const std::string& id, const char* kind, bool paused, const char* waiting, bool pausable)
{
    return base::Json()
        .set("command", id)
        .set("kind", kind)
        .set("state", paused ? "paused" : waiting)
        .set("can", canDo(true, !paused && pausable, paused));
}

} // namespace updraft::agent
