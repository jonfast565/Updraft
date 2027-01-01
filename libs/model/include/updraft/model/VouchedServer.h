// +--------------------------------------------------------------------------------------------------+
// | File:        VouchedServer.h                                                                     |
// | Description: A fleet server by its account's name and its key, 32 raw bytes: what whoever makes  |
// |              a join code vouches for.                                                            |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2027-01-01                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include <string>

namespace updraft
{

// A fleet server by its account's name and its key, 32 raw bytes: what whoever makes a join code vouches for.
struct VouchedServer
{
    std::string account;
    std::string key;
};

} // namespace updraft
