// +--------------------------------------------------------------------------------------------------+
// | File:        MainClient.h                                                                        |
// | Description: The client for old Windows from its command line on, allowing only one to run at a  |
// |              time.                                                                               |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2027-01-01                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "ClientLock.h"
#include "NtService.h"
#include "NtSystem.h"
#include "Win9xHost.h"
#include "updraft/legacy/Cli.h"

#include <cstdio>
#include <string>
#include <vector>
#include <windows.h>

using namespace updraft;

class MainClient
{
public:
    using Words = std::vector<std::string>;

    static int start(const Words& words);

private:
    static int once(const Words& words) { return in(win9x::Win9xHost::programFolder(), words, kPatience); }

    static constexpr int kPatience = 6; // seconds, for one that only asks the server

    static int watch(); // for the window, until there is news or it has something to do
    static void serve(const win9x::NtService::Pause& pause); // the service

    static int takeOver(const Words& words);
    static int msiStep(const Words& words); // for installer/updraft-old.wxs

    static int in(const std::string& folder, const Words& words, int patience);

    static int end(const std::string& why, legacy::Cli::Exit code)
    {
        std::puts(why.c_str());
        return int(code);
    }

    static int ended(const std::string& why)
    {
        return why.empty() ? int(legacy::Cli::Ok) : end(why, legacy::Cli::Failed);
    }
};
