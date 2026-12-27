#include "ScriptRunnerRun.h"

#include "updraft/agent/ScriptChunk.h"

#include <string>

using namespace updraft;
using namespace updraft::agent;

std::string ScriptRunnerRun::all(const std::string& stream) const
{
    std::string s;

    for (const ScriptChunk& c : chunks)
    {
        if (c.stream == stream)
        {
            s += c.data;
        }
    }

    return s;
}
