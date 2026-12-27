#include "updraft/base/Plist.h"

#include "updraft/base/Xml.h"
#include "updraft/base/XmlElement.h"

namespace updraft::base
{

Plist Plist::integer(std::int64_t n)
{
    return Plist(Integer
    {
        n
    });
}

Plist Plist::boolean(bool b)
{
    return Plist(Boolean
    {
        b
    });
}

Plist Plist::strings(const std::vector<std::string>& items)
{
    Array a;

    for (const std::string& s : items)
    {
        a.emplace_back(s);
    }

    return a;
}

void Plist::appendTo(XmlElement& parent) const
{
    if (const auto* s = std::get_if<std::string>(&m_v))
    {
        parent.add("string", *s);
    }
    else if (const auto* n = std::get_if<Integer>(&m_v))
    {
        parent.add("integer", std::to_string(n->n));
    }
    else if (const auto* b = std::get_if<Boolean>(&m_v))
    {
        parent.add(b->b ? "true" : "false");
    }
    else if (const auto* a = std::get_if<Array>(&m_v))
    {
        XmlElement& e = parent.add("array");
        for (const Plist& item : *a)
        {
            item.appendTo(e);
        }
    }
    else
    {
        XmlElement& e = parent.add("dict");
        for (const auto& [key, value] : std::get<Dict>(m_v))
        {
            e.add("key", key);
            value.appendTo(e);
        }
    }
}

std::string Plist::toXml(std::string* error) const
{
    XmlElement root
    {
        "plist",
        {
            { "version", "1.0" }
        },
        {},
        {}
    };

    appendTo(root);
    return Xml::write(root, error,
                      R"(plist PUBLIC "-//Apple//DTD PLIST 1.0//EN" "http://www.apple.com/DTDs/PropertyList-1.0.dtd")");
}

} // namespace updraft::base
