#include "updraft/base/Regex.h"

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

} // namespace

std::optional<Regex> Regex::compile(std::string_view pattern, std::string* err)
{
    // The pattern must stand on its own first, so that "a)(b" cannot close the anchoring group below.
    pcre2_code* bare = compileRaw(std::string(pattern), err, 0);

    if (!bare)
    {
        return std::nullopt;
    }

    pcre2_code_free(bare);
    auto c = std::make_unique<Code>();
    c->code = compileRaw("\\A(?:" + std::string(pattern) + ")\\z", err, 5); // Qt's anchoredPattern()

    if (!c->code)
    {
        return std::nullopt;
    }

    return Regex(std::move(c));
}

namespace
{

// QRegularExpression::wildcardToRegularExpression with path globbing (Unix rules), without the anchoring that
// compile() adds; nullopt for a class holding '/', which Qt turned into an invalid expression.
class Wildcard
{
public:
    static std::optional<std::string> translate(std::string_view wc)
    {
        std::string rx = "(?s:";

        for (std::size_t i = 0; i < wc.size();)
        {
            const char c = wc[i++];
            if (c == '*')
            {
                rx += "[^/]*";

                while (i < wc.size() && wc[i] == '*')
                {
                    ++i;
                }
            }
            else if (c == '?')
            {
                rx += "[^/]";
            }
            else if (c == '[')
            {
                if (!charClass(wc, &i, &rx))
                {
                    return std::nullopt;
                }
            }
            else
            {
                if (std::string_view("\\$()+.^{|}").find(c) != std::string_view::npos)
                {
                    rx += '\\';
                }

                rx += c;
            }
        }

        return rx + ")";
    }

private:
    // "[...]" from just after '['; "[!" is a negated class and a ']' right after the opening is a member.
    static bool charClass(std::string_view wc, std::size_t* i, std::string* rx)
    {
        *rx += '[';

        if (*i >= wc.size())
        {
            return true;
        }

        if (wc[*i] == '!')
        {
            *rx += '^';
            ++*i;
        }

        if (*i < wc.size() && wc[*i] == ']')
        {
            *rx += wc[(*i)++];
        }

        while (*i < wc.size() && wc[*i] != ']')
        {
            if (wc[*i] == '/')
            {
                return false;
            }

            if (wc[*i] == '\\')
            {
                *rx += '\\';
            }

            *rx += wc[(*i)++];
        }

        return true;
    }
};

} // namespace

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
