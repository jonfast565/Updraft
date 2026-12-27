// +--------------------------------------------------------------------------------------------------+
// | File:        Address.h                                                                           |
// | Description: Tells whether a text is one numeric network address, not a name or an any-address   |
// |              wildcard.                                                                           |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include <string>

namespace updraft::agent
{

class Address
{
public:
    // One numeric address: not a name, and not "every address of this machine".
    static bool single(const std::string& s);
};

} // namespace updraft::agent
