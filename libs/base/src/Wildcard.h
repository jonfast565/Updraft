// +--------------------------------------------------------------------------------------------------+
// | File:        Wildcard.h                                                                          |
// | Description: QRegularExpression::wildcardToRegularExpression with path globbing (Unix rules),    |
// |              without the anchoring that compile() adds; nullopt for a class holding '/', which   |
// |              Qt turned into an invalid expression.                                               |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#define PCRE2_CODE_UNIT_WIDTH 8
#include <pcre2.h>
#include <optional>
#include <string>
#include <string_view>

namespace updraft::base
{

// QRegularExpression::wildcardToRegularExpression with path globbing (Unix rules), without the anchoring that
// compile() adds; nullopt for a class holding '/', which Qt turned into an invalid expression.
class Wildcard
{
public:
    static std::optional<std::string> translate(std::string_view wc);

private:
    // One character, a run of '*' or a class from `*i` on, which moves past it.
    static bool translateNext(std::string_view wc, std::size_t* i, std::string* rx);
    // "[...]" from just after '['; "[!" is a negated class and a ']' right after the opening is a member.
    static bool charClass(std::string_view wc, std::size_t* i, std::string* rx);
};

} // namespace updraft::base
