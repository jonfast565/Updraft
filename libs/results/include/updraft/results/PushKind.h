// +--------------------------------------------------------------------------------------------------+
// | File:        PushKind.h                                                                          |
// | Description: How the results of one kind of push are read.                                       |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/results/Export.h"

#include <string>
#include <string_view>
#include <vector>

namespace updraft::results
{

// How the results of one kind of push are read. An action that is not in the table still gets the summary by outcome,
// and its output if the server has any, so a new action needs no code here.
struct UPDRAFT_RESULTS_EXPORT PushKind
{
    enum class Text
    {
        None,
        Output,
        InstallLog
    }; // what a machine sends besides its result
    enum class GroupBy
    {
        Output,
        Outcome
    };
    std::string action;
    std::string noun; // "script", "package job"
    Text text = Text::Output;
    GroupBy groupBy = GroupBy::Outcome;

    static const PushKind& of(std::string_view action);
    static const std::vector<PushKind>& all();
};

} // namespace updraft::results
