// +--------------------------------------------------------------------------------------------------+
// | File:        Ready.h                                                                             |
// | Description: A ready-made system setting, such as the firewall or screen lock, and its kind.     |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/model/SystemItem.h"

namespace updraft
{

struct Ready
{
    using Kind = SystemItem::Kind;

    const char* name;
    Kind kind;
};

} // namespace updraft
