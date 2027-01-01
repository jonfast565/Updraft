// +--------------------------------------------------------------------------------------------------+
// | File:        TypeOf.h                                                                            |
// | Description: The class TypeOf                                                                    |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2027-01-01                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include <Files.h>

namespace updraft::macos9
{

struct TypeOf
{
    const char* ending;
    OSType type;
    OSType creator;
};

} // namespace updraft::macos9
