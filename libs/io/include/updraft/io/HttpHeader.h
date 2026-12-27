// +--------------------------------------------------------------------------------------------------+
// | File:        HttpHeader.h                                                                        |
// | Description: One HTTP header: name and value.                                                    |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/io/Export.h"

#include <string>

namespace updraft::io
{

struct UPDRAFT_IO_EXPORT HttpHeader
{
    std::string name;
    std::string value;
};

} // namespace updraft::io
