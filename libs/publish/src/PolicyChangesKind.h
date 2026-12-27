// +--------------------------------------------------------------------------------------------------+
// | File:        PolicyChangesKind.h                                                                 |
// | Description: One kind of change to the policy: the fields it takes and how it is applied.        |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "PolicyChangesField.h"
#include "updraft/base/Json.h"
#include "updraft/publish/PolicyEditor.h"

namespace updraft::publish
{

struct PolicyChangesKind
{
    using Apply = std::string (*)(const base::Json&, PolicyEditor&);

    std::vector<PolicyChangesField> fields;
    Apply apply;
};

} // namespace updraft::publish
