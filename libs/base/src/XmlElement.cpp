#include "updraft/base/XmlElement.h"

#include <pugixml.hpp>

namespace updraft::base
{

XmlElement& XmlElement::add(std::string childName, std::string childText)
{
    children.push_back({ std::move(childName), {}, std::move(childText), {} });
    return children.back();
}

XmlElement& XmlElement::set(std::string attr, std::string value)
{
    attributes.emplace_back(std::move(attr), std::move(value));
    return *this;
}

const std::string* XmlElement::attribute(std::string_view attr) const
{
    for (const auto& [k, v] : attributes)
    {
        if (k == attr)
        {
            return &v;
        }
    }

    return nullptr;
}

} // namespace updraft::base
