// +--------------------------------------------------------------------------------------------------+
// | File:        AdminTermsBench.h                                                                   |
// | Description: A test setup for timed administrator rights, with a made-up computer and a clock    |
// |              and boot mark to move.                                                              |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-30                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "FakeComputer.h"
#include "support/Test.h"
#include "support/Wait.h"
#include "updraft/machine_care/AdminTerms.h"

using namespace updraft;
using namespace updraft::agent;

struct AdminTermsBench
{
    using Op = fleet::AccountChange::Op;
    using Computer = FakeComputer;

    Computer pc;
    std::string saved;
    base::TimePoint now = *base::Time::parseIso("2026-12-25T12:00:00Z");
    BootMark boot{ "one", 1000000 };
    std::vector<std::string> history;
    std::map<std::string, std::string> results;
    std::unique_ptr<AccountKeeper> keeper;
    std::unique_ptr<AdminTerms> terms;

    AdminTermsBench() { start(); }

    void start();

    std::string give(const std::string& who, int forMinutes);

    std::string change(Op op, const std::string& who)
    {
        const std::string id = "c" + std::to_string(results.size());

        terms->change(id, { op, who, op == Op::Admin ? std::optional<int>(0) : std::nullopt });
        UPDRAFT_TRY(results.contains(id), 10000);
        return results[id];
    }

    void pass(std::chrono::milliseconds t)
    {
        now += t;
        boot.uptimeMs += t.count();
    }

    void look()
    {
        terms->tick();
        test::Wait::wait(250); // the worker's thread, on a busy computer, too
    }
};
