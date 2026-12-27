// +--------------------------------------------------------------------------------------------------+
// | File:        Xml.h                                                                               |
// | Description: Writes and reads XML documents, refusing whatever could not be carried unchanged.   |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/base/Export.h"
#include "updraft/base/XmlElement.h"

#include <cstddef>
#include <string>
#include <string_view>

namespace updraft::base
{

class UPDRAFT_BASE_EXPORT Xml
{
public:
    // A UTF-8 document with its declaration (and `doctype`, the text inside <!DOCTYPE ...>), indented with tabs.
    // Refuses (empty result, *error set) a name that is not an XML name and text that is not valid UTF-8 or holds a
    // character XML 1.0 cannot carry (most control characters), a carriage return in element text (parsers read it
    // back as a line feed) and an element with both text and children: nothing is dropped or altered silently.
    static std::string write(const XmlElement& root, std::string* error, std::string_view doctype = {});
    // Parses a whole document into its root element (text of mixed content is joined). False with *error on any
    // parse error.
    static bool read(std::string_view document, XmlElement* root, std::string* error);

    static bool isName(std::string_view s);
    static bool isText(std::string_view utf8);

private:
    static bool nextCodePoint(std::string_view s, std::size_t& i, char32_t& cp);
    static bool isXmlChar(char32_t c);
    static bool isRepeated(const XmlElement& e, std::size_t index); // an attribute before it has the same name
    static bool checkTree(const XmlElement& e, std::string* error);
    static bool entitiesKnown(std::string_view d, std::string* error);
};

} // namespace updraft::base
