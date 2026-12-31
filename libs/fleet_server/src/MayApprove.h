// +--------------------------------------------------------------------------------------------------+
// | File:        MayApprove.h                                                                        |
// | Description: Whether whoever asks may cause a signature of the server                            |
// |              (accounts::Access::Approving), for what only sometimes leads to one: a tag or a     |
// |              smart group that decides who gets which software.                                   |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-30                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/base/Json.h"

#include <string>

// Whether whoever asks may cause a signature of the server (accounts::Access::Approving), for what only sometimes leads
// to one: a tag or a smart group that decides who gets which software. `why` and `hint` say what is missing when it is
// only the second factor (AccountsApi::unsure).
struct MayApprove
{
    bool may = false;
    std::string why;
    updraft::base::Json hint = updraft::base::Json::Object();

    std::string refusal(const std::string& otherwise) const { return why.empty() ? otherwise : why; }
};
