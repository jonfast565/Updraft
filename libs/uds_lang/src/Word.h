// +--------------------------------------------------------------------------------------------------+
// | File:        Word.h                                                                              |
// | Description: One word of a line as the script compiler splits it, unquoted and with its column   |
// |              for messages.                                                                       |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include <cstdlib>
#include <string>

namespace updraft::uds
{

struct Word
{
    std::string text;
    bool startsQuoted = false;
    int col = 1;
};

} // namespace updraft::uds
