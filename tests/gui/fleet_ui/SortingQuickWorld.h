// +--------------------------------------------------------------------------------------------------+
// | File:        SortingQuickWorld.h                                                                 |
// | Description: The console's machines page with three machines, categories and smart groups to     |
// |              sort them by.                                                                       |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-28                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "../support/FleetPeople.h"

using namespace updraft;
using namespace updraft::fleet_ui;

struct SortingQuickWorld : test::FleetPeople
{
    static inline const QString kHall = "0123456789abcdef";
    static inline const QString kDesk = "fedcba9876543210";
    static inline const QString kLobby = "1234123412341234";

    MachinesDesk* machines() const { return desk()->machines(); }

    FleetSorting* sorting() const { return core.sorting(); }

    void machine(const QString& id, const std::string& label, int free) const
    {
        report(R"({"type":"telemetry","machine":")" + id.toStdString() +
               R"(","platform":"macos-arm64","agent":"1.2.0","label":")" + label +
               R"(","host_groups":["lab"],"facts":{"disk.free_gb":)" + std::to_string(free) + "}}");
    }

    static base::Json json(const char* text)
    {
        std::string why;
        const auto parsed = base::Json::parse(text, &why);

        REQUIRE_MESSAGE(parsed, why);
        return *parsed;
    }

    void put(const std::string& path, const char* name, const base::Json& list, const std::string& token)
    {
        const auto answer =
            s.call("PUT", path, token,
                   base::Json().set(name, list).set("revision", s.call("GET", path, token).body["revision"]));

        REQUIRE_MESSAGE(answer.status == 200, answer.text);
    }

    // Three machines, two categories with values and two smart groups. Alice has a second factor from here on.
    void go();

    QStringList shown() const;

    QStringList filters() const;
};
