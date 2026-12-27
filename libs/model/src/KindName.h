// +--------------------------------------------------------------------------------------------------+
// | File:        KindName.h                                                                          |
// | Description: A kind of signed document and its name.                                             |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/model/DocumentKind.h"

namespace updraft
{

struct KindName
{
    DocumentKind kind;
    const char* name;
};

} // namespace updraft
