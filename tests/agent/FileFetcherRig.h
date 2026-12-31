// +--------------------------------------------------------------------------------------------------+
// | File:        FileFetcherRig.h                                                                    |
// | Description: A host serving one image, an agent's downloads folder and the fetcher's output and  |
// |              result.                                                                             |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-30                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "support/StaticHost.h"
#include "support/TempDir.h"
#include "support/TestLoop.h"
#include "updraft/agent/FileFetcher.h"
#include "updraft/agent_config/AgentConfig.h"
#include "updraft/io_curl/CurlHttpClient.h"

#include <optional>
#include <string>
#include <vector>

using namespace updraft;
using namespace updraft::agent;

// A host serving one image, an agent's downloads folder and the fetcher's output and result.
struct FileFetcherRig
{
    test::TempDir served;
    test::TempDir downloads;
    std::unique_ptr<test::StaticHost> host;
    io::CurlHttpClient http{ test::TestLoop::loop() };
    std::string image = std::string(300 * 1024, 'x') + "end of image";
    std::vector<ScriptChunk> chunks;
    std::optional<FileFetcher::Result> result;
    std::unique_ptr<FileFetcher> fetcher;

    bool start();

    AgentConfig::Downloads config() const
    {
        AgentConfig::Downloads otherDownloads;
        otherDownloads.enabled = true;
        otherDownloads.dir = downloads.path();
        otherDownloads.hosts = { "127.0.0.1" };

        return otherDownloads;
    }

    fleet::Fetch fetch() const;

    FileFetcher::Result run(const fleet::Fetch& f, std::int64_t lastSeq = 0, AgentConfig::Downloads d = {});

    std::string output() const;

    std::size_t gets() const { return host->requestsMatching("os.iso").size(); }
};
