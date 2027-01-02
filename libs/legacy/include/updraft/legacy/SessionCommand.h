// +--------------------------------------------------------------------------------------------------+
// | File:        SessionCommand.h                                                                    |
// | Description: How root's client on a Mac starts a program in the session of whoever is signed in. |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2027-01-01                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/legacy/Export.h"

#include <string>
#include <vector>

namespace updraft::legacy
{

// How root's client on a Mac starts a program in the session of whoever is signed in. Each generation of Mac OS X has
// its own way: 10.4 has one place for all programs that draw, 10.5 to 10.9 want a process that is in that session, and
// 10.10 and later the person's number. The program gives root's rights back itself.
class UPDRAFT_LEGACY_EXPORT SessionCommand
{
public:
    struct Person
    {
        int number = 0;  // their user id
        int process = 0; // one of theirs in that session, as the Dock
    };

    // `version`: "10.5.8". Empty: there is no way.
    static std::vector<std::string> line(const std::string& version, const Person& person, const std::string& program);
};

} // namespace updraft::legacy
