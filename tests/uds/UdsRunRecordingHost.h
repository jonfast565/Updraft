// +--------------------------------------------------------------------------------------------------+
// | File:        UdsRunRecordingHost.h                                                               |
// | Description: A script host that notes down lines and progress, answers boxes as told and can     |
// |              cancel.                                                                             |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "support/ListOps.h"
#include "updraft/uds/Host.h"

#include <cstdint>
#include <cstring>
#include <string>
#include <utility>
#include <vector>

using namespace updraft;
using namespace updraft::uds;

struct UdsRunRecordingHost : Host
{
    std::vector<std::string> lines;
    std::vector<std::pair<int, int>> progressCalls;
    std::string boxAnswer;
    int cancelAfter = -1;
    int calls = 0;

    void detail(const std::string& l) override { ::updraft::test::ListOps::append(lines, { l }); }

    void progress(int i, int n, const std::string&) override
    {
        ::updraft::test::ListOps::append(progressCalls, { std::make_pair(i, n) });
    }

    struct Step
    {
        std::int64_t done;
        std::int64_t total;
        std::string item;
    };

    std::vector<Step> steps;

    void stepProgress(std::int64_t d, std::int64_t t, const std::string& item) override;

    std::string messageBox(const std::string&, const std::string&, const std::string& sd) override
    {
        return boxAnswer.empty() ? sd : boxAnswer;
    }

    bool cancelled() override { return cancelAfter >= 0 && calls++ >= cancelAfter; }
};
