#include "FileFetcherRig.h"

#include "support/StaticHost.h"
#include "support/TestLoop.h"
#include "support/Wait.h"
#include "updraft/agent/FileFetcher.h"
#include "updraft/agent_config/AgentConfig.h"
#include "updraft/base/Crypto.h"
#include "updraft/base/Fs.h"

#include <string>

using namespace updraft;
using namespace updraft::agent;

bool FileFetcherRig::start()
{
    test::TestLoop::install();

    if (!base::Fs::writeFileAtomic(served.filePath("os.iso"), image))
    {
        return false;
    }

    host = std::make_unique<test::StaticHost>(served.path());
    return host->start();
}

fleet::Fetch FileFetcherRig::fetch() const
{
    fleet::Fetch fetch;
    fetch.name = "os.iso";
    fetch.url = host->baseUrl().toString() + "os.iso";
    fetch.sha256 = base::Crypto::sha256Hex(image);
    fetch.size = std::int64_t(image.size());

    return fetch;
}

FileFetcher::Result FileFetcherRig::run(const fleet::Fetch& f, std::int64_t lastSeq, AgentConfig::Downloads d)
{
    if (!d.enabled)
    {
        d = config();
    }

    result.reset();

    FileFetcher::Options options;
    options.lastSeq = lastSeq;
    FileFetcher::Host host;

    host.chunk = [this](const ScriptChunk& c)
    {
        chunks.push_back(c);
    };

    host.done = [this](const FileFetcher::Result& r)
    {
        result = r;
    };

    fetcher = std::make_unique<FileFetcher>(http, test::TestLoop::loop(), d, options, host);
    fetcher->start(f);

    const auto done = [&]
    {
        return result.has_value();
    };

    test::Wait::waitFor(done, 15000);
    return result.value_or(FileFetcher::Result
    {
        "timeout",
        "timeout",
        {},
        0
    });
}

std::string FileFetcherRig::output() const
{
    std::string text;

    for (const ScriptChunk& c : chunks)
    {
        text += c.data;
    }

    return text;
}
