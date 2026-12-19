#include "updraft/base/XmlWriter.h"

#include "updraft/base/Text.h"

namespace updraft::base {

// Closes a pending start tag; says whether text was the last thing written (then no indent comes before what follows).
bool XmlWriter::finishStartTag(bool contents)
{
    const bool hadText = m_wroteSomething;
    m_wroteSomething = contents;
    if (!m_inStartTag) return hadText;
    if (m_inEmpty) {
        m_out += "/>";
        m_open.pop_back();
        m_lastWasStart = false;
    } else {
        m_out += '>';
    }
    m_inStartTag = m_inEmpty = false;
    m_wroteToken = true;
    return hadText;
}

void XmlWriter::indent(std::size_t level)
{
    if (m_wroteDeclaration || m_wroteToken) m_out += '\n';
    m_out.append(level * 4, ' ');
}

std::string XmlWriter::escaped(std::string_view text, bool attribute)
{
    std::u16string out;
    for (const char16_t c : Text::toUtf16(text)) {
        const bool valid = c == u'\t' || c == u'\n' || c == u'\r' || (c >= 0x20 && c != 0xFFFE && c != 0xFFFF);
        if (!valid) { m_error = true; continue; }
        switch (c) {
        case u'&': out += u"&amp;"; break;
        case u'<': out += u"&lt;"; break;
        case u'>': out += u"&gt;"; break;
        case u'"': out += u"&quot;"; break;
        case u'\t': out += attribute ? u"&#9;" : u"\t"; break;
        case u'\n': out += attribute ? u"&#10;" : u"\n"; break;
        case u'\r': out += attribute ? u"&#13;" : u"\r"; break;
        default: out += c;
        }
    }
    return Text::fromUtf16(out);
}

void XmlWriter::startDocument()
{
    finishStartTag(false);
    m_out += "<?xml version=\"1.0\" encoding=\"UTF-8\"?>";
    m_wroteDeclaration = true;
}

void XmlWriter::dtd(std::string_view text)
{
    finishStartTag(true);
    if (m_autoFormat) m_out += '\n';
    m_out += text;
    if (m_autoFormat) m_out += '\n';
}

void XmlWriter::startElement(std::string_view name)
{
    if (!finishStartTag(false) && m_autoFormat) indent(m_open.size());
    m_out += '<';
    m_out += name;
    m_open.emplace_back(name);
    m_inStartTag = m_lastWasStart = m_wroteToken = true;
}

void XmlWriter::emptyElement(std::string_view name)
{
    startElement(name);
    m_inEmpty = true;
}

void XmlWriter::attribute(std::string_view name, std::string_view value)
{
    if (!m_inStartTag) return;
    m_out += ' ';
    m_out += name;
    m_out += "=\"" + escaped(value, true) + '"';
    m_wroteToken = true;
}

void XmlWriter::defaultNamespace(std::string_view uri) { attribute("xmlns", uri); }

void XmlWriter::characters(std::string_view text)
{
    finishStartTag(true);
    m_out += escaped(text, false);
}

void XmlWriter::textElement(std::string_view name, std::string_view text)
{
    startElement(name);
    characters(text);
    endElement();
}

void XmlWriter::endElement()
{
    if (m_open.empty()) return;
    if (m_inStartTag && !m_inEmpty) {   // nothing inside: <name/>
        m_out += "/>";
        m_lastWasStart = m_inStartTag = false;
        m_open.pop_back();
        return;
    }
    // closing a pending empty element can leave nothing open: Qt indented to level -1, a bare new line
    if (!finishStartTag(false) && !m_lastWasStart && m_autoFormat) indent(m_open.empty() ? 0 : m_open.size() - 1);
    if (m_open.empty()) return;   // the start tag was an empty element: closing it was all there was
    m_out += "</" + m_open.back() + '>';
    m_open.pop_back();
    m_lastWasStart = false;
}

void XmlWriter::endDocument()
{
    while (!m_open.empty()) endElement();
    if (m_wroteDeclaration || m_wroteToken) m_out += '\n';   // formatted or not, as Qt did
}

} // namespace updraft::base
