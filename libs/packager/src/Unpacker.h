// +--------------------------------------------------------------------------------------------------+
// | File:        Unpacker.h                                                                          |
// | Description: The system program and arguments that unpack one archive.                           |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include <string>
#include <vector>

namespace updraft::packager
{

struct Unpacker
{
    std::string program;
    std::vector<std::string> args;
};

} // namespace updraft::packager
