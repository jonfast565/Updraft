// +--------------------------------------------------------------------------------------------------+
// | File:        SystemKeeperBench.h                                                                 |
// | Description: A test setup for keeping system settings, over a computer that is a table, with its |
// |              locks and clock.                                                                    |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-30                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "Computer.h"
#include "support/TempDir.h"
#include "updraft/base/Json.h"
#include "updraft/base/Text.h"
#include "updraft/machine_facts/SystemRecordFile.h"
#include "updraft/model/SystemItem.h"
#include "updraft/model/SystemKeeper.h"

#include <doctest/doctest.h>

#include <cmath>
#include <map>

using namespace updraft;
using namespace updraft::agent;

struct SystemKeeperBench
{
    using Kind = SystemItem::Kind;

    static base::Json json(const std::string& text)
    {
        std::string why;
        const auto parsed = base::Json::parse(text, &why);

        REQUIRE_MESSAGE(parsed, why);
        return *parsed;
    }

    test::TempDir dir;
    Computer c;
    std::int64_t now = 1'000'000;
    std::set<Kind> locked;
    std::vector<std::string> said; // of the last pass

    std::string folder; // below dir

    std::string file() const { return dir.path() + folder + SystemRecordFile::kName; }

    SystemKeeper keeper();

    std::map<std::string, SystemState> pass(const std::string& system, bool onTrial = false);

    std::string is(const std::map<std::string, SystemState>& all, const std::string& id) const
    {
        const auto it = all.find(id);

        return it == all.end() ? "(nothing)" : SystemState::word(it->second.is);
    }

    std::string changes() const { return base::Text::join(said, "; "); }
};
