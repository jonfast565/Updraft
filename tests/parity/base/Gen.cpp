#include "Gen.h"

#include "updraft/base/XmlElement.h"

#include <cstring>
#include <QtCore>

std::string Gen::text()
{
    static const char* pieces[] =
    {
        "a", "Z", " ", "&", "<", ">", "\"", "'", "]]>", "\t", "\n", "&amp;", "\u00e9", "\u00a0", "\U0001F600", "\uFFFD",
        "/", "%"
    };

    std::string s;

    for (int i = int(m_rng.bounded(6)); i > 0; --i)
    {
        s += pieces[m_rng.bounded(int(std::size(pieces)))];
    }

    return s;
}

updraft::base::XmlElement Gen::tree(int depth)
{
    updraft::base::XmlElement e
    {
        name(),
        {},
        {},
        {}
    };

    for (int i = int(m_rng.bounded(3)); i > 0; --i)
    {
        std::string k = name() + std::to_string(i); // attribute names must be unique
        e.attributes.emplace_back(k, text());
    }

    if (depth > 0 && m_rng.bounded(2))
    {
        for (int i = int(m_rng.bounded(4)); i > 0; --i)
        {
            e.children.push_back(tree(depth - 1));
        }
    }
    else
    {
        e.text = text();

        // a leading / trailing space would read back the same, but text that is only white space is indentation
        if (!e.text.empty() && e.text.find_first_not_of(" \t\n") == std::string::npos)
        {
            e.text += "x";
        }
    }

    return e;
}
