// +--------------------------------------------------------------------------------------------------+
// | File:        TrustFileMachine.h                                                                  |
// | Description: An agent that follows a publisher through changing keys and trust files, as the     |
// |              trust file tests need it.                                                           |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-28                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "AgentFixture.h"
#include "Fixture.h"
#include "Published.h"
#include "TestEngine.h"

#include <map>
#include <memory>

struct TrustFileMachine
{
    Fixture f;
    AgentConfig cfg;
    std::unique_ptr<TestEngine> engine;
    std::map<std::string, Published> packages;
    std::vector<test::Operator> later; // the keys the publisher's account gets one after the other

    bool init();

    void start()
    {
        engine.reset();
        engine = std::make_unique<TestEngine>(cfg);

        std::string err;

        REQUIRE_MESSAGE(engine->start(&err), err);
    }

    void check() { REQUIRE(runUntilIdle(*engine)); }

    Account& account() { return f.fleet.account(f.publisher.id()); }

    void certify(const test::Operator& key)
    {
        f.fleet.certify(f.publisher.id(), 3000 * test::TestFleet::kDay, key.pair);
    }

    void dropOldest() { account().certificates.erase(account().certificates.begin()); }

    void keep(const std::string& version)
    {
        f.fleet.file.keptReleases.push_back(base::Crypto::sha256Hex(f.manifests.at(version)));
    }

    void publishNext()
    {
        ++f.fleet.file.serial;
        f.publishTrust();
    }

    std::string installed() const { return f.installed(engine->db()); }

    std::int64_t policy() const { return engine->db().currentPolicySerial().value_or(0); }

    std::int64_t trusts() const { return engine->trust().serial(); }

    std::size_t certificates() const { return engine->trust().file()->find(f.publisher.id())->certificates.size(); }
};
