// +--------------------------------------------------------------------------------------------------+
// | File:        ServerWorld.h                                                                       |
// | Description: A fleet with a server, which answers.                                               |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "support/TestFleet.h"
#include "updraft/base/Crypto.h"
#include "updraft/discover/Answer.h"
#include "updraft/model/KeyFingerprint.h"

using namespace updraft;
using namespace updraft::discover;

// A fleet with a server, which answers.
struct ServerWorld
{
    static inline const std::string kTls = std::string(64, 'a');

    test::TestFleet fleet;
    std::string server = fleet.service("server", { "policy", "settings", "software" });
    std::string person = fleet.person("alex", { "release" });
    std::string random = base::Crypto::randomBytes(Question::kRandom);

    Answer::About about(const std::string& url = "https://192.0.2.10:8444") const
    {
        return { KeyFingerprint::of(fleet.trust().home()), "Test fleet", { url, kTls, "http://192.0.2.10:8446" } };
    }
};
