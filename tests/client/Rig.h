// +--------------------------------------------------------------------------------------------------+
// | File:        Rig.h                                                                               |
// | Description: An approved remote desktop command and the offer made of it, for testing what the   |
// |              machine being viewed believes.                                                      |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "support/Operator.h"
#include "support/Operators.h"

#include <cstdio>

using namespace updraft;

struct Rig
{
    test::Operator alex
    {
        "Alex from IT",
        { "desktop" }
    };
    base::TimePoint now = base::Time::now();
    std::string machine = std::string(32, 'a');
    fleet::Command command;

    explicit Rig(fleet::DesktopGrant::Scope scope = fleet::DesktopGrant::Scope::Control);

    // The accounts as an agent passes them on
    static base::Json accounts(const std::vector<const test::Operator*>& who)
    {
        return *base::Json::parse(test::Operators::fleet(who).json());
    }

    base::Json offer() const;
};
