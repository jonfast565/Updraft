#include "ScriptRunnerRun.h"

#include "updraft/agent_run/ScriptChunk.h"

#include <string>

using namespace updraft;
using namespace updraft::agent;

std::string ScriptRunnerRun::all(const std::string& stream) const
{
    std::string text;

    for (const ScriptChunk& c : chunks)
    {
        if (c.stream == stream)
        {
            text += c.data;
        }
    }

    return text;
}
