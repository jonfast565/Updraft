// +--------------------------------------------------------------------------------------------------+
// | File:        CatalogChangesType.h                                                                |
// | Description: The type a field of a catalogue change has to be.                                   |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/base/Text.h"

namespace updraft::publish
{

enum class CatalogChangesType
{
    Text,
    Number,
    Object,
    List
};

} // namespace updraft::publish
