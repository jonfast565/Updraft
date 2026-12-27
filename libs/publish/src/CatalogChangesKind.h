// +--------------------------------------------------------------------------------------------------+
// | File:        CatalogChangesKind.h                                                                |
// | Description: One kind of change to the catalogue: the fields it takes and how it is applied.     |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "CatalogChangesField.h"
#include "Judge.h"
#include "updraft/publish/CatalogEditor.h"

namespace updraft::publish
{

struct CatalogChangesKind
{
    using Apply = std::string (*)(const base::Json&, CatalogEditor&, const Judge&);

    std::vector<CatalogChangesField> fields;
    Apply apply;
};

} // namespace updraft::publish
