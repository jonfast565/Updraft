#pragma once
#include "updraft/base/Export.h"

#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace updraft::base {

// One XML element: attributes, then either text or child elements. Writers build a tree of these; Xml turns it into
// a document (through pugixml, which stays out of this header) and back.
struct UPDRAFT_BASE_EXPORT XmlElement {
    std::string name;
    std::vector<std::pair<std::string, std::string>> attributes;
    std::string text;
    std::vector<XmlElement> children;

    XmlElement &add(std::string childName, std::string childText = {});   // appends a child, returns it
    XmlElement &set(std::string attr, std::string value);                 // appends an attribute, returns *this
    const std::string *attribute(std::string_view attr) const;            // nullptr when absent
};

class UPDRAFT_BASE_EXPORT Xml {
public:
    // A UTF-8 document with its declaration (and `doctype`, the text inside <!DOCTYPE ...>), indented with tabs.
    // Refuses (empty result, *error set) a name that is not an XML name and text that is not valid UTF-8 or holds a
    // character XML 1.0 cannot carry (most control characters), a carriage return in element text (parsers read it
    // back as a line feed) and an element with both text and children: nothing is dropped or altered silently.
    static std::string write(const XmlElement &root, std::string *error, std::string_view doctype = {});
    // Parses a whole document into its root element (text of mixed content is joined). False with *error on any
    // parse error.
    static bool read(std::string_view document, XmlElement *root, std::string *error);

    static bool isName(std::string_view s);
    static bool isText(std::string_view utf8);
};

} // namespace updraft::base
