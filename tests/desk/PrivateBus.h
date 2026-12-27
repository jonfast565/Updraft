// +--------------------------------------------------------------------------------------------------+
// | File:        PrivateBus.h                                                                        |
// | Description: A bus of the test's own, in its own folder.                                         |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "support/TempDir.h"
#ifdef UPDRAFT_TEST_DBUS
#include "support/Process.h"
#endif

#ifdef UPDRAFT_TEST_DBUS
#include <algorithm>
#include <unistd.h>
#endif
#include <cstring>

using namespace updraft;
#ifdef UPDRAFT_TEST_DBUS
// A bus of the test's own, in its own folder.
class PrivateBus
{
public:
    std::string address;

    bool start();

    ~PrivateBus() { stop(); }

    void stop()
    {
        m_daemon.kill();
        m_daemon.waitForFinished(5000);
    }

private:
    test::TempDir m_dir;
    test::Process m_daemon;
};

#endif
