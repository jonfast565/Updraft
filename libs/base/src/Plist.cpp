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
    Array object;

    for (const std::string& s : items)
    {
        object.emplace_back(s);
    }

    return object;
}

void Plist::appendTo(XmlElement& parent) const
{
    if (const auto* text = std::get_if<std::string>(&m_v))
    {
        parent.add("string", *text);
    }
    else if (const auto* number = std::get_if<Integer>(&m_v))
    {
        parent.add("integer", std::to_string(number->n));
    }
    else if (const auto* boolean = std::get_if<Boolean>(&m_v))
    {
        parent.add(boolean->b ? "true" : "false");
    }
    else if (const auto* array = std::get_if<Array>(&m_v))
    {
        XmlElement& element = parent.add("array");
        for (const Plist& item : *array)
        {
            item.appendTo(element);
        }
    }
    else
    {
        XmlElement& element = parent.add("dict");
        for (const auto& [key, value] : std::get<Dict>(m_v))
        {
            element.add("key", key);
            value.appendTo(element);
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
