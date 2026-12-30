// +--------------------------------------------------------------------------------------------------+
// | File:        Shop.h                                                                              |
// | Description: A machine whose agent.json names no product at all.                                 |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-30                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "AgentFixture.h"
#include "Fixture.h"
#include "TestEngine.h"

#include <filesystem>

namespace fs = std::filesystem;

// A machine whose agent.json names no product at all.
struct Shop
{
    Fixture f;
    AgentConfig cfg;
    std::unique_ptr<TestEngine> e;

    Shop()
    {
        REQUIRE(f.init());
        cfg = f.config();
        cfg.products.clear();
    }

    void release(const std::string& version, const std::string& text)
    {
        std::string why;
        const auto package = f.makePackage(version, { { "app.txt", text } }, &why);

        REQUIRE_MESSAGE(!package.pkg.empty(), why);
        f.publish(version, package);
    }

    // With version 1.0.0 published, offered and in the policy.
    void stock()
    {
        release("1.0.0", "one");
        f.offer("acme-app", Fixture::release());
        f.setPolicy(1, "1.0.0");
    }

    // This agent, installed where the fixture's product goes, with 9.0.0 of itself published and granted.
    void ownAgent();

    // The same agent, but Windows Installer brought it: it is to take the release's .msi (tests/swap/msi_stand_in.cpp).
    void ownPackage();
    // The same, but dpkg brought it. `kept`: the approved release of the version that runs is there, with its .deb.
    void ownDeb(bool kept);
    void releaseOwn(const std::string& version, const std::string& kind, const std::string& name,
                    const std::string& package);

    // A system and a desktop that Updraft Fleet's window runs on (ConsoleNeeds), in the terms of whatever plays the
    // machine.
    void desktop() const;

    // What the fleet puts on this machine from its next start on, as a report's answer would have brought it.
    void assign(const std::string& assigned, const std::string& denied = "[]");

    std::int64_t serial = 0;
    std::function<updraft::base::TimePoint()> clock;

    TestEngine& start();

    void check() { REQUIRE(runUntilIdle(*e)); }

    void settle()
    {
        const auto done = [&]
        {
            return !e->busy();
        };

        REQUIRE(updraft::test::Wait::waitFor(done, 30000));
    }

    updraft::base::Json at(const std::string& id = "acme-app") const;

    std::string state(const std::string& id = "acme-app") const { return at(id)["state"].asString(); }

    std::string installWhy(const std::string& id = "acme-app") const { return at(id)["install"].asString(); }

    std::string removeWhy(const std::string& id = "acme-app") const { return at(id)["remove"].asString(); }

    std::string file() const { return readAll(f.instDir() + "/bin/app.txt"); }

    std::string installed() const { return f.installed(e->db()); }
};
