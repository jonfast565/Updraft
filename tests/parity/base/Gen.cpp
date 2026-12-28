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

    std::string text;

    for (int i = int(m_rng.bounded(6)); i > 0; --i)
    {
        text += pieces[m_rng.bounded(int(std::size(pieces)))];
    }

    return text;
}

updraft::base::XmlElement Gen::tree(int depth)
{
    updraft::base::XmlElement element
    {
        name(),
        {},
        {},
        {}
    };

    for (int i = int(m_rng.bounded(3)); i > 0; --i)
    {
        std::string currentText = name() + std::to_string(i); // attribute names must be unique

        element.attributes.emplace_back(currentText, text());
    }

    if (depth > 0 && m_rng.bounded(2))
    {
        for (int i = int(m_rng.bounded(4)); i > 0; --i)
        {
            element.children.push_back(tree(depth - 1));
        }
    }
    else
    {
        element.text = text();

        // a leading / trailing space would read back the same, but text that is only white space is indentation
        if (!element.text.empty() && element.text.find_first_not_of(" \t\n") == std::string::npos)
        {
            element.text += "x";
        }
    }

    return element;
}
