// +--------------------------------------------------------------------------------------------------+
// | File:        Reference.h                                                                         |
// | Description: The parts of a relative reference (RFC 3986 section 4.2), still encoded.            |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include <cctype>
#include <string_view>

namespace updraft::base
{

// The parts of a relative reference (RFC 3986 section 4.2), still encoded.
struct Reference
{
    std::string_view path;
    std::string_view query;
    std::string_view fragment;
    bool hasQuery = false;
    bool hasFragment = false;

    static bool hasScheme(std::string_view r);

    static Reference split(std::string_view r);
};

} // namespace updraft::base
