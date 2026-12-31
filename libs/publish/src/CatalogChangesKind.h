// +--------------------------------------------------------------------------------------------------+
// | File:        CatalogChangesKind.h                                                                |
// | Description: One kind of change to the catalogue: the fields it takes and how it is applied.     |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-30                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "ChangeField.h"
#include "Judge.h"
#include "updraft/publish/CatalogEditor.h"

namespace updraft::publish
{

struct CatalogChangesKind
{
    using Apply = std::string (*)(const base::Json&, CatalogEditor&, const Judge&);

    std::vector<ChangeField> fields;
    Apply apply;
};

} // namespace updraft::publish
