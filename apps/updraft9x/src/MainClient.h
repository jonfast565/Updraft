// +--------------------------------------------------------------------------------------------------+
// | File:        MainClient.h                                                                        |
// | Description: The client for old Windows from its command line on, allowing only one to run at a  |
// |              time.                                                                               |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "ClientLock.h"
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
    static int once(const Words& words) { return in(win9x::Win9xHost::programFolder(), words, 0); }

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
