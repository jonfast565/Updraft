// +--------------------------------------------------------------------------------------------------+
// | File:        Shells.h                                                                            |
// | Description: The shells that terminal tests start: the system's plain one, with its home in a    |
// |              given folder.                                                                       |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-30                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/agent_run/ExternalInstaller.h"
#include "updraft/base/Fs.h"
#include "updraft/base/Platform.h"
#include "updraft/base/Text.h"
#include "updraft/terminal/Shell.h"

#include <doctest/doctest.h>

#include <cerrno>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>

namespace termtest
{

using namespace updraft;
using namespace updraft::terminal;

class Shells
{
public:
    static constexpr bool kWindows =
#ifdef _WIN32
        true;
#else
        false;
#endif
    static Shell plain(const std::string& home)
    {
        Shell shell;
        shell.program = kWindows ? base::Environment::system().value("SystemRoot") + "\\System32\\cmd.exe" : "/bin/sh";
        shell.account = "tester";
        shell.home = home;

        return shell;
    }

    static base::Environment clean(const std::string& home)
    {
        base::Environment environment =
            agent::ExternalInstaller::cleanEnvironment(base::Platform::osName(base::Platform::currentOs()));

        environment.insert("HOME", home);
        environment.insert("PS1", "$ ");
        return environment;
    }

    // What an agent under test starts: the account's own profile and home folder are never read.
    static std::string forAgent(const std::string& home)
    {
        if (kWindows)
        {
            return base::Text::replaceAll(plain(home).program, "\\", "/"); // as an owner writes it in JSON
        }

        const std::string file = home + "/shell";

        REQUIRE(base::Fs::writeFileAtomic(file, "#!/bin/sh\ncd '" + home + "'\nHOME='" + home +
                                                    "' PS1='$ ' ENV= exec /bin/sh\n"));
        std::filesystem::permissions(base::Fs::path(file), std::filesystem::perms::owner_all);
        return file;
    }

    // A line whose output differs from what is typed, so an echo is not taken for it: it prints ready-<word>.
    static std::string say(const std::string& word)
    {
        return kWindows ? "echo rea^dy-" + word + "\r" : "echo rea''dy-" + word + "\r";
    }
};

} // namespace termtest
