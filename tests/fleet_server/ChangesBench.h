// +--------------------------------------------------------------------------------------------------+
// | File:        ChangesBench.h                                                                      |
// | Description: Sends a machine's reports to a server store day by day and reads back the changes   |
// |              it noted.                                                                           |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-28                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "Store.h"

using namespace updraft;

struct ChangesBench
{
    test::Store s;

    explicit ChangesBench(const std::string& url)
        : s(url)
    {}

    void send(base::Json entry, int days = 0) const { s.report(std::move(entry), days); }

    void state(const std::string& products, const std::string& rest = {}, int days = 0) const
    {
        const auto parsed = base::Json::parse(R"({"type":"state","machine":")" + test::Store::kMachine +
                                              R"(","platform":"linux-x86_64","agent":"1.0.0","products":[)" + products +
                                              "]" + rest + "}");

        REQUIRE(parsed);
        send(*parsed, days);
    }

    void facts(const std::string& facts) const;

    void disks(const std::string& list) const
    {
        const auto optional =
            list.empty() ? std::optional(base::Json()) : base::Json::parse(R"({"volumes":[],"disks":[)" + list + "]}");

        REQUIRE(optional);
        send(base::Json().set("type", "disks").set("machine", test::Store::kMachine).set("report", *optional));
    }

    // "item: before > after" of each, the oldest first; what was asked for is written down once
    std::vector<std::string> changes(const std::string& machine = test::Store::kMachine) const;
};
