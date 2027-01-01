// +--------------------------------------------------------------------------------------------------+
// | File:        MovingServer.h                                                                      |
// | Description: A fleet server that gets another address, for clients of old systems.               |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "FindBench.h"
#include "LocalDatagrams.h"
#include "OldPc.h"

using namespace updraft;

// A fleet server that gets another address, for clients of old systems.
struct MovingServer : test::FindBench
{
    int shouts = 0;

    void canAsk(test::OldPc& pc)
    {
        pc.m.onDatagrams = [this]
        {
            return std::make_unique<LocalDatagrams>(s->server().findPort(), &shouts);
        };
    }

    void move()
    {
        const std::string before = url();

        s->stop();
        open();
        REQUIRE(url() != before);
    }
};
