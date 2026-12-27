// +--------------------------------------------------------------------------------------------------+
// | File:        HeaderList.h                                                                        |
// | Description: Finds a header by name, whatever its letter case.                                   |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/io/HttpHeader.h"

#include <string_view>
#include <vector>

namespace updraft::io
{

class HeaderList
{
public:
    static std::string find(const std::vector<HttpHeader>& headers, std::string_view name);
};

} // namespace updraft::io
