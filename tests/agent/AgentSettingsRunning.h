// +--------------------------------------------------------------------------------------------------+
// | File:        AgentSettingsRunning.h                                                              |
// | Description: A real updraftd in a folder of its own.                                             |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-28                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "support/Sys.h"
#include "support/TempDir.h"
#include "updraft/base/Process.h"
#include "updraft/settings/SettingRows.h"
#include "updraft/settings/SettingsEdit.h"

#include <doctest/doctest.h>

#include <atomic>
#include <cmath>
#include <thread>

using namespace updraft;
using namespace updraft::settings;

// A real updraftd in a folder of its own.
class AgentSettingsRunning
{
public:
    static base::Json json(const std::string& text)
    {
        std::string why;
        const auto parsed = base::Json::parse(text, &why);

        REQUIRE_MESSAGE(parsed, why);
        return *parsed;
    }

public:
    explicit AgentSettingsRunning(const std::string& more = "");

    ~AgentSettingsRunning()
    {
        over = true;
        thread.join();
    }

    // Asks until the answer is as wanted: the agent starts again in between.
    bool answers(const std::function<bool(const base::Json&)>& good, const std::string& method = "settings",
                 const std::string& socket = "-settings");

    SettingRows rows();

    base::Process::Outcome change(const SettingsEdit& e, const std::string& hash = "");

    test::TempDir dir;
#ifdef _WIN32
    std::string pipe = "updraft-tst-settings-" + std::to_string(test::Sys::pid()); // a name, not a file
#else
    std::string pipe = dir.path() + "/a";
#endif
    std::string file = dir.path() + "/agent.json";
    std::string state = dir.path() + "/state";
    std::atomic<bool> over{ false };
    std::thread thread;
    base::Json last;
};
