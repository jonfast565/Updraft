// +--------------------------------------------------------------------------------------------------+
// | File:        XmlElement.h                                                                        |
// | Description: One XML element: attributes, then either text or child elements.                    |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/base/Export.h"

#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace updraft::base
{

// One XML element: attributes, then either text or child elements. Writers build a tree of these; Xml turns it into
// a document (through pugixml, which stays out of this header) and back.
struct UPDRAFT_BASE_EXPORT XmlElement
{
    std::string name;
    std::vector<std::pair<std::string, std::string>> attributes;
    std::string text;
    std::vector<XmlElement> children;

    XmlElement& add(std::string childName, std::string childText = {}); // appends a child, returns it
    XmlElement& set(std::string attr, std::string value);               // appends an attribute, returns *this
    const std::string* attribute(std::string_view attr) const;          // nullptr when absent
};

} // namespace updraft::base
