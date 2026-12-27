// +--------------------------------------------------------------------------------------------------+
// | File:        TypeName.h                                                                          |
// | Description: A kind of vendor installer and its name.                                            |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/model/InstallerSpec.h"

namespace updraft
{

struct TypeName
{
    InstallerSpec::Type type;
    const char* name;
};

} // namespace updraft
