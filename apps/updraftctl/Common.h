// +--------------------------------------------------------------------------------------------------+
// | File:        Common.h                                                                            |
// | Description: Options several commands share, and what they become.                               |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "Cli.h"
#include "updraft/base/CommandLine.h"
#include "updraft/uds/CompileOptions.h"
#include "updraft/uds/Diagnostic.h"

#include <cstdio>
#include <cstdlib>
#include <iostream>
#include <map>

using namespace updraft;

// Options several commands share, and what they become.
class Common
{
public:
    static base::CommandLine::Option platform()
    {
        return { "platform", "os-arch", "Target platform (default: this machine)", "", { "p" } };
    }

    static base::CommandLine::Option payload()
    {
        return { "payload", "dir", "Payload directory (File globs resolve here)", "" };
    }

    static base::CommandLine::Option define()
    {
        return { "define", "name=value", "Define NAME[=VALUE] for the preprocessor", "", { "D" }, true };
    }

    static base::CommandLine::Option output(const std::string& help) { return { "output", "file", help, "", { "o" } }; }

    static Cli& script(Cli& c) { return c.add(platform()).add(payload()).add(define()); }

    static std::map<std::string, std::string> defines(const std::vector<std::string>& list, bool* ok);

    static bool compileOptions(const Cli& c, uds::CompileOptions* o);

    static void print(const std::vector<uds::Diagnostic>& d)
    {
        for (const auto& x : d)
        {
            std::cerr << x.toString() << "\n";
        }
    }

    static bool write(const std::string& path, std::string_view data);
};
