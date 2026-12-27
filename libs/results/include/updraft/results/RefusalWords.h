// +--------------------------------------------------------------------------------------------------+
// | File:        RefusalWords.h                                                                      |
// | Description: A machine that refuses a command says so with a code; this says it in words.        |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/results/Export.h"

#include <string>

namespace updraft::results
{

// A machine that refuses a command says so with a code; this says it in words. A code nobody knows stays as it is.
class UPDRAFT_RESULTS_EXPORT RefusalWords
{
public:
    static std::string of(const std::string& code);
};

} // namespace updraft::results
