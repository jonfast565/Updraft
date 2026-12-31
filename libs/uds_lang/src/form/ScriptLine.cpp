#include "ScriptLine.h"

namespace updraft::uds
{

using T = ScriptText;
using base::Text;

std::string ScriptLine::utf8(std::u16string_view s)
{
    return Text::fromUtf16(s);
}

bool ScriptLine::nameChar(char16_t c)
{
    return (c >= u'a' && c <= u'z') || (c >= u'A' && c <= u'Z') || (c >= u'0' && c <= u'9') || c == u'_';
}

std::vector<std::size_t> ScriptLine::references(std::u16string_view code, const std::string& variable)
{
    std::vector<std::size_t> out;

    for (std::size_t i = 0; i + 1 < code.size(); ++i)
    {
        if (code[i] != u'$')
        {
            continue;
        }

        if (code[i + 1] == u'$')
        {
            ++i;
            continue;
        }

        if (code[i + 1] == u'\\')
        {
            i += 2;
            continue;
        }

        const std::size_t from = i + (code[i + 1] == u'(' ? 2 : 1);
        std::size_t to = from;

        while (to < code.size() && nameChar(code[to]))
        {
            ++to;
        }

        if (T::ieq(utf8(code.substr(from, to - from)), variable))
        {
            out.push_back(from);
        }

        i = to > from ? to - 1 : i;
    }

    return out;
}

} // namespace updraft::uds
