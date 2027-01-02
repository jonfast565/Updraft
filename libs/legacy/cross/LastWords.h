// +--------------------------------------------------------------------------------------------------+
// | File:        LastWords.h                                                                         |
// | Description: What a program can still say when it can't go on, from its std::terminate handler.  |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2027-01-01                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include <string>

namespace updraft::legacy
{

// What a program can still say when it can't go on, from its std::terminate handler. The C library would show a box
// that somebody has to close, and nobody may be there.
class LastWords
{
public:
    static std::string why(); // the kind of the exception nobody caught
};

} // namespace updraft::legacy
