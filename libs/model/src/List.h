// +--------------------------------------------------------------------------------------------------+
// | File:        List.h                                                                              |
// | Description: One list of items under system.*, such as services or files, with its kind.         |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/model/SystemItem.h"

namespace updraft
{

struct List
{
    using Kind = SystemItem::Kind;

    const char* path;
    const char* prefix;
    Kind kind;
};

} // namespace updraft
