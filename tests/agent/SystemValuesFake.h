// +--------------------------------------------------------------------------------------------------+
// | File:        SystemValuesFake.h                                                                  |
// | Description: A folder in place of / and tools that answer from a table and remember what they    |
// |              were told. systemctl works on `on`.                                                 |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-30                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "support/TempDir.h"
#include "updraft/base/Fs.h"
#include "updraft/base/Process.h"
#include "updraft/machine_facts/SystemHost.h"

#include <doctest/doctest.h>

#include <algorithm>
#include <cmath>
#include <filesystem>
#include <map>
#include <set>

using namespace updraft;
using namespace updraft::agent;

// A folder in place of / and tools that answer from a table and remember what they were told. systemctl works on `on`.
struct SystemValuesFake
{
    using Outcome = base::Process::Outcome;

    static Outcome printed(std::string text, int exitCode = 0)
    {
        Outcome outcome;
        outcome.started = true;
        outcome.exitCode = exitCode;
        outcome.output = std::move(text);

        return outcome;
    }

    test::TempDir dir{ base::Fs::utf8(std::filesystem::temp_directory_path()) + "/values-XXXXXX" };
    std::map<std::string, Outcome> tools; // "ufw status": by the program's name and its arguments
    std::set<std::string> on;
    std::vector<std::string> told;
    std::map<std::string, std::pair<std::string, std::string>> prefs; // "file key" -> type, value

    SystemHost host()
    {
        const auto exec = [this](const std::string& p, const std::vector<std::string>& a)
        {
            return run(p, a);
        };

        return SystemHost(exec, dir.path());
    }

    SystemValuesFake& file(const std::string& path, const std::string& text = "")
    {
        REQUIRE(base::Fs::makeDirs(base::Fs::utf8(base::Fs::path(dir.path() + path).parent_path())));
        REQUIRE(base::Fs::writeFileAtomic(dir.path() + path, text));
        return *this;
    }

    std::string read(const std::string& path) const
    {
        return base::Fs::readFile(dir.path() + path, 1 << 20).value_or("(none)");
    }

    bool was(const std::string& what) const { return std::ranges::find(told, what) != told.end(); }

    std::string none =
        "The domain/default pair of (%1, %2) does not exist"; // what `defaults` says of a value that isn't there

private:
    Outcome run(const std::string& program, const std::vector<std::string>& args);

    Outcome systemctl(const std::vector<std::string>& a);

    Outcome defaults(const std::vector<std::string>& a);
};
