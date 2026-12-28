// +--------------------------------------------------------------------------------------------------+
// | File:        AlertsBench.h                                                                       |
// | Description: A desk on a store whose clock the suite moves, a minute at a time as the server     |
// |              does.                                                                               |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-28                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "../../apps/updraft-fleet-server/AlertDesk.h"
#include "Store.h"
#include "support/MailSink.h"

#include <set>

using namespace updraft;

// A desk on a store whose clock the suite moves, a minute at a time as the server does.
struct AlertsBench
{
    static base::Json telemetry(const std::string& machine, const std::string& label, base::Json facts,
                                int interval = 60);

    static base::Json diskRule();

    test::Store s;
    std::set<std::string> line;
    std::unique_ptr<AlertDesk> desk;
    base::TimePoint now;
    int changes = 0;
    test::MailSink sink;
    fleet::AlertSettings set;

    explicit AlertsBench(const std::string& url = "sqlite::memory:")
        : s(url),
          now(s.now)
    {
        std::string why;

        REQUIRE(s.machines->setRules(diskRule()["rules"], &why));
        start();
    }

    void start();

    void mailOn();

    void apply()
    {
        REQUIRE_MESSAGE(set.problem().empty(), set.problem().c_str());
        REQUIRE(AlertStore(*s.db).save(set, "alice", now));
        desk.reset();
        start();
    }

    void report(const std::string& machine, const std::string& label, double freeGb, int interval = 60)
    {
        REQUIRE(s.reports->store(base::Json(base::Json::Array
        {
            telemetry(machine, label, base::Json().set("disk.free_gb", freeGb), interval)
        }),
                                 now) == 1);
        desk->heard(machine, now);
    }

    void pass(int howMany)
    {
        for (int i = 0; i < howMany; ++i)
        {
            now += std::chrono::minutes(1);
            desk->tick(now);
        }
    }

    // A minute, and then as many moments as the message on its way needs.
    void passAndSend(int howMany)
    {
        pass(howMany);
        std::this_thread::sleep_for(std::chrono::milliseconds(150));
        pass(1);
    }

    std::vector<AlertStore::Alert> raised() const;
};
