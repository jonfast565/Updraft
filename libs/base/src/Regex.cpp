#include "updraft/base/Regex.h"

#include "Wildcard.h"

#define PCRE2_CODE_UNIT_WIDTH 8
#include <pcre2.h>

namespace updraft::base
{

struct Regex::Code
{
    pcre2_code* code = nullptr;

    ~Code() { pcre2_code_free(code); }
};

Regex::Regex(std::unique_ptr<Code> c)
    : m_code(std::move(c))
{}

Regex::Regex(Regex&&) noexcept = default;
Regex& Regex::operator=(Regex&&) noexcept = default;
Regex::~Regex() = default;

namespace
{

// \C (one code unit) is refused: in UTF mode it can split a character, and it meant a UTF-16 unit to the Qt code.
constexpr uint32_t kOptions = PCRE2_UTF | PCRE2_NEVER_BACKSLASH_C;

pcre2_code* compileRaw(const std::string& pattern, std::string* err, std::size_t shift)
{
    int code = 0;
    PCRE2_SIZE offset = 0;
    pcre2_code* c =
        pcre2_compile(reinterpret_cast<PCRE2_SPTR>(pattern.data()), pattern.size(), kOptions, &code, &offset, nullptr);

    if (!c && err)
    {
        PCRE2_UCHAR buf[256];

        pcre2_get_error_message(code, buf, sizeof buf);

        *err = reinterpret_cast<const char*>(buf) + std::string(" at offset ") +
               std::to_string(offset >= shift ? offset - shift : 0);
    }

    return c;
}

}

std::optional<Regex> Regex::compile(std::string_view pattern, std::string* err)
{
    // The pattern must stand on its own first, so that "a)(b" cannot close the anchoring group below.
    pcre2_code* bare = compileRaw(std::string(pattern), err, 0);

    if (!bare)
    {
        return std::nullopt;
    }

    pcre2_code_free(bare);

    auto code = std::make_unique<Code>();
    code->code = compileRaw("\\A(?:" + std::string(pattern) + ")\\z", err, 5); // Qt's anchoredPattern()

    if (!code->code)
    {
        return std::nullopt;
    }

    return Regex(std::move(code));
}

std::optional<Regex> Regex::fromWildcard(std::string_view pattern, bool caseInsensitive)
{
    const auto rx = Wildcard::translate(pattern);

    if (!rx)
    {
        return std::nullopt;
    }

    return compile(caseInsensitive ? "(?i)" + *rx : *rx);
}

bool Regex::matchesWhole(std::string_view subject) const
{
    pcre2_match_data* md = pcre2_match_data_create_from_pattern(m_code->code, nullptr);

    if (!md)
    {
        return false;
    }

    const int rc =
        pcre2_match(m_code->code, reinterpret_cast<PCRE2_SPTR>(subject.data()), subject.size(), 0, 0, md, nullptr);

    pcre2_match_data_free(md);
    return rc >= 0; // invalid UTF-8 is an error (< 0): no match
}

} // namespace updraft::base
