#include "OsPackagesRig.h"

#include "Gate.h"
#include "support/TestLoop.h"
#include "updraft/agent/PackageJob.h"
#include "updraft/agent/PackageRunner.h"

#ifdef _WIN32
#include <process.h>
#endif
#include <cstdlib>
#include <string>

using namespace updraft;
using namespace updraft::agent;

OsPackagesRig::OsPackagesRig(Gate config, bool root)
{
    PackageRunner::Options o;
    o.granted = [names = config.granted](const std::string& name)
    {
        return std::ranges::find(names, name) != names.end() || std::ranges::find(names, "*") != names.end();
    };

    o.config = std::move(config);
    o.root = root;
    o.dirs = apt.dirs();
    PackageRunner::Host h;
    h.chunk = [this](const std::string& id, const ScriptChunk& c)
    {
        output[id] += c.data;
    };

    h.result = [this](const std::string& id, const PackageJob::Result& r)
    {
        results[id] = r;
    };

    h.save = [this](const std::string& s)
    {
        saved = s;
    };

    runner = std::make_unique<PackageRunner>(test::TestLoop::loop(), std::move(o), std::move(h));
}
