// +--------------------------------------------------------------------------------------------------+
// | File:        Chars.h                                                                             |
// | Description: Tells which ASCII characters may stand where in a URL or reference.                 |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include <cctype>
#include <string>
#include <string_view>

namespace updraft::base
{

class Chars
{
public:
    static bool alpha(char c) { return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z'); }

    static bool digit(char c) { return c >= '0' && c <= '9'; }

    static bool hex(char c) { return digit(c) || (c >= 'a' && c <= 'f') || (c >= 'A' && c <= 'F'); }

    static bool unreserved(char c) { return alpha(c) || digit(c) || c == '-' || c == '.' || c == '_' || c == '~'; }

    static bool subDelim(char c) { return std::string_view("!$&'()*+,;=").find(c) != std::string_view::npos; }

    // Every character is allowed by `extra`, unreserved, a sub-delimiter, or part of a valid %XX escape.
    static bool valid(std::string_view s, std::string_view extra);

    static std::string lower(std::string_view s);

private:
    static bool isEscapeAt(std::string_view s, std::size_t at); // the '%' at `at` begins a whole %XX
};

} // namespace updraft::base
