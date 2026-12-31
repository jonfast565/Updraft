// +--------------------------------------------------------------------------------------------------+
// | File:        PolicyChangesKind.h                                                                 |
// | Description: One kind of change to the policy: the fields it takes and how it is applied.        |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-30                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "ChangeField.h"
#include "updraft/base/Json.h"
#include "updraft/publish/PolicyEditor.h"

namespace updraft::publish
{

struct PolicyChangesKind
{
    using Apply = std::string (*)(const base::Json&, PolicyEditor&);

    std::vector<ChangeField> fields;
    Apply apply;
};

} // namespace updraft::publish
