// +--------------------------------------------------------------------------------------------------+
// | File:        Looking.h                                                                           |
// | Description: Somebody who looks for fleet servers, and one that can move.                        |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "FindBench.h"
#include "updraft/keys/KnownFleet.h"

using namespace updraft;

// Somebody who looks for fleet servers, and one that can move.
struct Looking : test::FindBench
{
    test::TempDir folder;
    std::string file = folder.path() + "/found.json";
    keys::KnownFleet known{ std::string() };

    discover::Seeker::Ask seek();

    std::string home() const { return s->base(); }

    void knowRoot()
    {
        std::string why;

        REQUIRE_MESSAGE(known.setRoot(fleet.root.front(), &why), why);
    }

    std::string move()
    {
        const std::string before = home();

        s->stop();
        open();
        REQUIRE(home() != before);
        return before;
    }
};
