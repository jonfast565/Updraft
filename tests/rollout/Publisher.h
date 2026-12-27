// +--------------------------------------------------------------------------------------------------+
// | File:        Publisher.h                                                                         |
// | Description: A publisher: an account that may do what a rollout needs, and a signed policy with  |
// |              acme-app 2.0.0 everywhere.                                                          |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "support/Operator.h"
#include "support/TestFleet.h"
#include "updraft/base/Crypto.h"
#include "updraft/publish/PolicyFile.h"
#include "updraft/publish/RingApproval.h"

using namespace updraft;
using namespace updraft::publish;

// A publisher: an account that may do what a rollout needs, and a signed policy with acme-app 2.0.0 everywhere.
struct Publisher
{
    test::Operator pat = test::Operator::everything("Pat");
    base::Crypto::KeyPair& keys = pat.pair;
    test::TestFleet fleet = fleetOf(pat);
    Trust trust = fleet.trust();

    static test::TestFleet fleetOf(const test::Operator& p, const std::vector<std::string>& needsTwo = {});

    PolicyFile policy(const std::string& version = "2.0.0", int pct = 100,
                      const std::vector<std::pair<std::string, std::string>>& pins = {}) const;

    RingApproval::Request request(const std::string& reason = {}) const;
};
