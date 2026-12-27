// +--------------------------------------------------------------------------------------------------+
// | File:        Ran.h                                                                               |
// | Description: A script that ran encrypted on a real agent, signed by a console that is gone.      |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "../../agent/Fixture.h"
#include "../../agent/TestEngine.h"
#include "ScriptWorld.h"

using namespace updraft;

// A script that ran encrypted on a real agent, signed by a console that is gone.
struct Ran
{
    static inline const QString kSecret = "the-secret-word";

    static FleetServer::Options options()
    {
        FleetServer::Options o = test::ScriptWorld::options();
        o.http.maxRequest = 4 * 1024 * 1024;
        o.keepBodies = true;
        return o;
    }

    test::ScriptWorld w
    {
        options(),
        false
    };
    Fixture f;
    std::unique_ptr<TestEngine> agent;
    QTimer asks;
    QString command;
    QString me;

    Ran();
};
