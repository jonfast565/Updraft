// +--------------------------------------------------------------------------------------------------+
// | File:        Bench.h                                                                             |
// | Description: A release folder and a fake GitHub with a signing key, to publish policies to in    |
// |              tests.                                                                              |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-28                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "support/FakeGitHub.h"
#include "support/TempDir.h"
#include "support/TestFleet.h"
#include "updraft/base/Crypto.h"
#include "updraft/publish/Destination.h"
#include "updraft/publish/PolicyFile.h"

using namespace updraft;

struct Bench
{
    test::TempDir dir;
    test::FakeGitHub gh;
    base::Crypto::KeyPair keys = base::Crypto::generateKeyPair();
    Trust pub; // whose signatures the machines accept
    publish::Destination folder;
    publish::Destination github;

    static Trust with(const base::Crypto::KeyPair& k)
    {
        test::TestFleet fleet;

        fleet.enter("pat", Account::Kind::Person, { Right::kPolicy }, "Pat", k);
        return fleet.trust();
    }

    Bench();

    // The next edit of `from`: another target for the product.
    publish::PolicyFile next(const publish::PolicyFile& from, const std::string& version) const;
};
