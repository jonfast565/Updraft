#include "OsPackagesRig.h"

#include "Gate.h"
#include "support/TestLoop.h"
#include "updraft/agent_work/PackageJob.h"
#include "updraft/agent_work/PackageRunner.h"

#ifdef _WIN32
#include <process.h>
#endif
#include <algorithm>
#include <cstdlib>
#include <string>

using namespace updraft;
using namespace updraft::agent;

OsPackagesRig::OsPackagesRig(Gate config, bool root)
{
    PackageRunner::Options options;

    options.granted = [names = config.granted](const std::string& name)
    {
        return std::ranges::find(names, name) != names.end() || std::ranges::find(names, "*") != names.end();
    };

    options.config = std::move(config);
    options.root = root;
    options.dirs = apt.dirs();

    PackageRunner::Host host;

    host.chunk = [this](const std::string& id, const ScriptChunk& c)
    {
        output[id] += c.data;
    };

    host.result = [this](const std::string& id, const PackageJob::Result& r)
    {
        results[id] = r;
    };

    host.save = [this](const std::string& s)
    {
        saved = s;
    };

    host.savePins = [this](const std::string& s)
    {
        pins = s;
    };

    runner = std::make_unique<PackageRunner>(test::TestLoop::loop(), std::move(options), std::move(host));
}
