// +--------------------------------------------------------------------------------------------------+
// | File:        LinuxNames.h                                                                        |
// | Description: How dpkg and rpm want names and versions to be.                                     |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-29                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/installers/Export.h"

#include <string>

namespace updraft::installers
{

// How dpkg and rpm want names and versions to be.
class UPDRAFT_INSTALLERS_EXPORT LinuxNames
{
public:
    // "1.2.0-beta.1" -> "1.2.0~beta.1" (sorts before 1.2.0 in dpkg and rpm); other '-' become '.'
    static std::string version(const std::string& semver);
    // Lowercase letters, digits, '+', '-', '.', at least two characters, starting with a letter or digit
    static std::string package(const std::string& product);

private:
    static const char* dashesFor(unsigned char byte); // for one byte of a character that is not ASCII
};

} // namespace updraft::installers
