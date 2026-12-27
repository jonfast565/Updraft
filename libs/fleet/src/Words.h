// +--------------------------------------------------------------------------------------------------+
// | File:        Words.h                                                                             |
// | Description: Says what is wrong with a text written for people: its length, lines and            |
// |              characters.                                                                         |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include <cstddef>
#include <string>
#include <string_view>

namespace updraft::fleet
{

class Words
{
public:
    static std::string problem(std::string_view s, std::size_t max, bool lines, const std::string& what);
};

} // namespace updraft::fleet
