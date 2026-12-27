// +--------------------------------------------------------------------------------------------------+
// | File:        UfwRule.h                                                                           |
// | Description: One line of `ufw show added`, as far as it says who may come in.                    |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include <cstddef>
#include <string>
#include <string_view>
#include <vector>

namespace updraft::agent
{

// One line of `ufw show added`, as far as it says who may come in.
struct UfwRule
{
    static std::vector<std::string> wordsOf(std::string_view line);

    bool in = false;
    bool allow = false;
    bool bound = false; // only for the computer itself
    // both empty: every port
    std::string ports;
    std::string app;
    std::string protocol; // "" = both

    static UfwRule of(const std::string& line);

    static std::string joined(const std::vector<std::string>& w, std::size_t from);
};

} // namespace updraft::agent
