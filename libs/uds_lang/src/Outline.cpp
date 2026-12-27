#include "Outline.h"

#include "updraft/uds/Lexer.h"

#include <algorithm>

namespace updraft::uds
{

Outline::Outline(View script, std::size_t lineStart)
{
    bool inBlockComment = false;
    for (std::size_t at = 0; at <= script.size();)
    {
        const std::size_t end = std::min(script.find(u'\n', at), script.size());

        if (at == lineStart)
        {
            where = m_now;
            commented = inBlockComment;
        }

        read(Lexer::tokenize16(Lexer::stripComments16(script.substr(at, end - at), &inBlockComment)));
        at = end + 1;
    }
}

void Outline::read(const std::vector<Lexer::Token16>& t)
{
    if (t.empty())
    {
        return;
    }

    const auto word = [&t](std::size_t i)
    {
        return i < t.size() ? base::Text::fromUtf16(t[i].text) : std::string();
    };

    const std::string command = T::lower(word(0)).substr(0, word(0).find('.'));

    if (command == "section" || command == "function")
    {
        m_now = Where::Block;
    }

    if (command == "sectionend" || command == "functionend" || command == "pageend")
    {
        m_now = Where::Header;
    }

    if (command == "page" && T::ieq(word(1), "custom"))
    {
        m_now = Where::CustomPage;
    }

    if (command == "function")
    {
        functions.push_back(word(1));
    }

    if (command == "langstring")
    {
        variables.push_back(word(1));
    }

    if (command == "!define")
    {
        defines.push_back(word(1));
    }

    if (command == "field" && T::ieq(word(1), "check"))
    {
        checks.push_back(word(2));
    }

    if (command != "var")
    {
        return;
    }

    for (std::size_t i = 1; i < t.size(); ++i)
    {
        if (!word(i).starts_with('/'))
        {
            variables.push_back(word(i));
        }
    }
}

} // namespace updraft::uds
