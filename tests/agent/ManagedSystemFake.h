// +--------------------------------------------------------------------------------------------------+
// | File:        ManagedSystemFake.h                                                                 |
// | Description: Answers by how a command line begins; several answers to the same are given in      |
// |              turn, the last one again and again.                                                 |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-30                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/base/Process.h"
#include "updraft/machine_care/SystemTools.h"
#include "updraft/manage/Process.h"

#include <doctest/doctest.h>

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <deque>
#include <utility>

using namespace updraft;
using namespace updraft::agent;
using namespace updraft::manage;

// Answers by how a command line begins; several answers to the same are given in turn, the last one again and again.
struct ManagedSystemFake
{
    using Outcome = base::Process::Outcome;

    static Outcome said(const std::string& text, int code = 0)
    {
        Outcome outcome;
        outcome.started = true;
        outcome.exitCode = code;
        outcome.output = text;

        return outcome;
    }

    std::vector<std::pair<std::string, std::deque<Outcome>>> answers;
    std::vector<std::string> asked;
    std::vector<manage::Process> processes;

    void on(const std::string& begins, std::deque<Outcome> o) { answers.emplace_back(begins, std::move(o)); }

    Outcome answer(const std::string& program, const std::vector<std::string>& args);

    SystemTools tools();

    bool wasAsked(const std::string& begins) const
    {
        const auto matches = [&](const std::string& l)
        {
            return l.starts_with(begins);
        };

        return std::ranges::any_of(asked, matches);
    }
};
