// +--------------------------------------------------------------------------------------------------+
// | File:        Regex.h                                                                             |
// | Description: A Perl-compatible regular expression (PCRE2, UTF-8 mode), for patterns that come    |
// |              from scripts and configs.                                                           |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/base/Export.h"

#include <memory>
#include <optional>
#include <string>
#include <string_view>

namespace updraft::base
{

// A Perl-compatible regular expression (PCRE2, UTF-8 mode), for patterns that come from scripts and configs.
class UPDRAFT_BASE_EXPORT Regex
{
public:
    // nullopt with the reason ("missing closing parenthesis at offset 3") when the pattern does not compile on its
    // own, or uses \C (a single code unit, which can split a UTF-8 character).
    static std::optional<Regex> compile(std::string_view pattern, std::string* err = nullptr);
    // A file-name wildcard ('*', '?', "[a-z]", "[!a]"), as Qt's fromWildcard read it for paths: '*' and '?' never
    // match '/', "**" is one '*', and a class holding '/' is invalid (no match). nullopt when it does not compile.
    static std::optional<Regex> fromWildcard(std::string_view pattern, bool caseInsensitive);
    // The whole of `subject` matches (as \A(?:pattern)\z); invalid UTF-8 never matches.
    bool matchesWhole(std::string_view subject) const;

    Regex(Regex&&) noexcept;
    Regex& operator=(Regex&&) noexcept;
    ~Regex();

private:
    struct Code;
    explicit Regex(std::unique_ptr<Code> c);
    std::unique_ptr<Code> m_code;
};

} // namespace updraft::base
