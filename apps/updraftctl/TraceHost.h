// +--------------------------------------------------------------------------------------------------+
// | File:        TraceHost.h                                                                         |
// | Description: --trace: one line per instruction, with the variables it changed.                   |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-28                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "ConsoleHost.h"
#include "updraft/base/Text.h"
#include "updraft/uds/TraceEvent.h"

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <iosfwd>
#include <map>
#include <memory>

using namespace updraft;

// --trace: one line per instruction, with the variables it changed. Values of secret variables (the Activation key)
// are masked wherever they appear.
struct TraceHost : ConsoleHost
{
    bool lines = false;
    bool breakOnFail = false;
    bool on = false;
    std::unique_ptr<std::ofstream> json;
    std::vector<std::string> secretVars;
    std::map<std::string, std::string> secrets; // value -> mask, as they become known

    bool wantsTrace() const override { return on; }

    std::string mask(std::string s) const
    {
        for (const auto& [value, m] : secrets)
        {
            s = base::Text::replaceAll(s, value, m);
        }

        return s;
    }

    void learn(const std::string& var, const std::string& value)
    {
        const bool secret = std::ranges::find(secretVars, var) != secretVars.end();
        if (secret && base::Text::utf16Length(value) >= 4)
        {
            secrets[value] = "••••";
        }
    }

    static std::string quoted(const std::string& s) { return '"' + base::Text::replaceAll(s, "\"", "\\\"") + '"'; }

    static bool scratchVar(const std::string& k) // $0..$9, $R0..$R9
    {
        const std::string_view part = k.starts_with('R') ? std::string_view(k).substr(1) : std::string_view(k);

        return part.size() == 1 && part[0] >= '0' && part[0] <= '9';
    }

    void trace(const uds::TraceEvent& e) override;

private:
    void writeJson(const uds::TraceEvent& e);

    void printLine(const uds::TraceEvent& e);

    void printStop(const uds::TraceEvent& e);
};
