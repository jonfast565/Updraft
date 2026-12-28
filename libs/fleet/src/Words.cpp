#include "Words.h"

#include "updraft/base/Text.h"

#include <algorithm>
#include <cstddef>

namespace updraft::fleet
{

std::string Words::problem(std::string_view s, std::size_t max, bool lines, const std::string& what)
{
    if (base::Text::trimmed(s).empty())
    {
        return what + " is empty";
    }

    if (base::Text::utf16Length(s) > max)
    {
        return what + " can have at most " + std::to_string(max) + " characters";
    }

    auto matches = [lines](char c)
    {
        return (static_cast<unsigned char>(c) >= 0x20 && c != 0x7f) || (lines && c == '\n');
    };

    const bool plain = std::all_of(s.begin(), s.end(), std::move(matches));

    return plain && base::Text::sanitizeUtf8(s) == s ? std::string() : what + " must be plain text";
}

} // namespace updraft::fleet
