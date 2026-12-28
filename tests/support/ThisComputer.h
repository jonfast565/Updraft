// +--------------------------------------------------------------------------------------------------+
// | File:        ThisComputer.h                                                                      |
// | Description: Makes this computer work for a test fleet, in memory, for the length of one test.   |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-28                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
// The fleet that this computer works for, for one test: in memory, and none again afterwards.
#include "TestFleet.h"
#include "updraft/keys/KnownFleet.h"

#include <memory>
#include <string>

namespace updraft::test
{

class ThisComputer
{
public:
    ThisComputer() { forget(); }

    explicit ThisComputer(const TestFleet& fleet) { know(fleet); }

    ~ThisComputer() { forget(); }

    ThisComputer(const ThisComputer&) = delete;
    ThisComputer& operator=(const ThisComputer&) = delete;

    static void know(const TestFleet& fleet)
    {
        auto known = std::make_unique<keys::KnownFleet>(std::string());
        std::string why;

        REQUIRE_MESSAGE(known->setRoot(fleet.root.front(), &why), why);
        REQUIRE_MESSAGE(known->take(fleet.json(), fleet.sig(), &why) == Trust::Taken::Changed, why);
        keys::KnownFleet::use(std::move(known));
    }

    static void forget() { keys::KnownFleet::use(std::make_unique<keys::KnownFleet>(std::string())); }
};

} // namespace updraft::test
