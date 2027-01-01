// +--------------------------------------------------------------------------------------------------+
// | File:        CodeWords.h                                                                         |
// | Description: Why an operation with files did not work, as a sentence for people.                 |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2027-01-01                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/files/Export.h"

#include <string>

namespace updraft::files
{

// Why an operation with files did not work, as a sentence for people.
class UPDRAFT_FILES_EXPORT CodeWords
{
public:
    static std::string of(const std::string& code); // "" for one that has no words
};

} // namespace updraft::files
