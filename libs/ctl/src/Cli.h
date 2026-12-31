// +--------------------------------------------------------------------------------------------------+
// | File:        Cli.h                                                                               |
// | Description: One subcommand's options. run() parses; a result other than kContinue is the exit   |
// |              code (an error, or --help shown).                                                   |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-30                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/base/CommandLine.h"

#include <cstdio>
#include <cstdlib>

using namespace updraft;

// One subcommand's options. run() parses; a result other than kContinue is the exit code (an error, or --help shown).
class Cli
{
public:
    static constexpr int kOk = 0;
    static constexpr int kUsage = 2;

public:
    static constexpr int kContinue = -1;

    explicit Cli(const std::string& command)
        : m_p("updraftctl " + command, "")
    {}

    Cli& add(base::CommandLine::Option o)
    {
        m_p.add(std::move(o));
        return *this;
    }

    int parse(const std::vector<std::string>& args, std::size_t minPos, std::size_t maxPos);

    bool isSet(std::string_view n) const { return m_p.isSet(n); }

    std::string value(std::string_view n) const { return m_p.value(n); }

    std::vector<std::string> values(std::string_view n) const { return m_p.values(n); }

    const std::string& arg(std::size_t i) const { return m_p.positional()[i]; }

private:
    base::CommandLine m_p;
};
