// +--------------------------------------------------------------------------------------------------+
// | File:        CatalogChangesField.h                                                               |
// | Description: A field a catalogue change may have: its name, its type and whether it is needed.   |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "CatalogChangesType.h"

namespace updraft::publish
{

struct CatalogChangesField
{
    const char* name;
    CatalogChangesType type;
    bool needed;
};

} // namespace updraft::publish
