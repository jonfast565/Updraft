#pragma once
#include "updraft/base/Export.h"

#include <string>
#include <string_view>
#include <vector>

namespace updraft::base {

// Streaming XML writer with the output QXmlStreamWriter gave (the same bytes, so files written before and after the
// move compare equal): with auto-formatting, a new line and four spaces per level before every element that does not
// follow text, and a final new line once a declaration or tag was written. Text escapes & < > ", attributes also tab, CR and LF. Characters XML cannot hold (controls other than
// tab, CR, LF; U+FFFE, U+FFFF) are left out and hasError() is set. Input is UTF-8; invalid bytes become U+FFFD.
// Element and attribute names are written as given: callers pass constants.
class UPDRAFT_BASE_EXPORT XmlWriter {
public:
    explicit XmlWriter(bool autoFormat = false) : m_autoFormat(autoFormat) {}

    void startDocument();                                    // <?xml version="1.0" encoding="UTF-8"?>
    void dtd(std::string_view text);
    void startElement(std::string_view name);
    void emptyElement(std::string_view name);                // <name/>, attributes may follow
    void attribute(std::string_view name, std::string_view value);
    void defaultNamespace(std::string_view uri);              // xmlns="uri" on the open start tag
    void characters(std::string_view text);
    void textElement(std::string_view name, std::string_view text);
    void endElement();
    void endDocument();                                      // closes what is open

    const std::string &text() const { return m_out; }
    bool hasError() const { return m_error; }

private:
    bool finishStartTag(bool contents);
    void indent(std::size_t level);
    std::string escaped(std::string_view text, bool attribute);

    std::string m_out;
    std::vector<std::string> m_open;
    bool m_autoFormat;
    bool m_inStartTag = false, m_inEmpty = false, m_lastWasStart = false, m_wroteSomething = false, m_error = false;
    bool m_wroteDeclaration = false, m_wroteToken = false;   // what decides the new lines Qt wrote
};

} // namespace updraft::base
