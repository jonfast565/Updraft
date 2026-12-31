// +--------------------------------------------------------------------------------------------------+
// | File:        NetbootRig.h                                                                        |
// | Description: A boot server on 127.0.0.1 with a downloads folder holding a kernel and an initrd,  |
// |              and what it reported.                                                               |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-30                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "support/TempDir.h"
#include "support/TestLoop.h"
#include "support/Wait.h"
#include "updraft/agent_work/BootServer.h"
#include "updraft/base/Crypto.h"
#include "updraft/base/Fs.h"

#include <optional>
#include <string>
#include <vector>
#ifndef _WIN32
#include <unistd.h>
#endif

using namespace updraft;
using namespace updraft::agent;

// A boot server on 127.0.0.1 with a downloads folder holding a kernel and an initrd, and what it reported.
struct NetbootRig
{
    static std::string sha(const std::string& s) { return base::Crypto::sha256Hex(s); }

#if defined(__linux__)
    // The loopback interface's name: lo on Linux.
    static constexpr const char* kLoopback = "lo";
#endif

#if !(defined(__linux__))
    static constexpr const char* kLoopback = "lo0";
#endif

    static NetbootConfig lab();

    test::TempDir downloads;
    test::TempDir state;
    const std::string kernel = "kernel bytes " + std::string(70000, 'k');
    const std::string initrd = "initrd bytes " + std::string(90000, 'i');
    std::vector<std::string> lines;
    std::optional<std::string> outcome;
    std::optional<std::string> code;
    std::string saved;
    std::int64_t lastSeq = 0;
    std::unique_ptr<BootServer> server;

    NetbootRig()
    {
        test::TestLoop::install();
        base::Fs::writeFileAtomic(downloads.filePath("vmlinuz"), kernel);
        base::Fs::writeFileAtomic(downloads.filePath("initrd.gz"), initrd);
    }

    BootServer& make(NetbootConfig c = lab());

    fleet::BootProfile profile(const std::string& mac, const std::string& host) const;

    fleet::Netboot two() const
    {
        fleet::Netboot netboot;
        netboot.profiles = { profile("52:54:00:00:00:01", "web01"), profile("52:54:00:00:00:02", "web02") };

        return netboot;
    }

    bool verified()
    {
        const auto done = [&]
        {
            return server->plan() && server->plan()->verified;
        };

        return test::Wait::waitFor(done, 10000);
    }

    std::string output() const;

    std::string token(int i) const { return server->plan()->tokens[std::size_t(i)]; }
};
