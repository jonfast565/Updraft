// +--------------------------------------------------------------------------------------------------+
// | File:        CarriedStepBack.h                                                                   |
// | Description: A StepBack as the policy carries it: the text that was signed, and its signatures   |
// |              as in a .sig file.                                                                  |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/model/Export.h"

#include <string>

namespace updraft
{

// A StepBack as the policy carries it: the text that was signed, and its signatures as in a .sig file.
struct UPDRAFT_MODEL_EXPORT CarriedStepBack
{
    std::string document;
    std::string signatures;
};

} // namespace updraft
