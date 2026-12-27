// +--------------------------------------------------------------------------------------------------+
// | File:        Backend.h                                                                           |
// | Description: The shell snippet or paths.d file that holds a product's environment changes        |
// |              outside Windows.                                                                    |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include <string>

namespace updraft::uds
{

struct Backend
{
    std::string file;
    bool pathsD = false;
};

} // namespace updraft::uds
