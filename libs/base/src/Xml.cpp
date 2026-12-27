#include "updraft/base/Xml.h"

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

namespace
{

// Decodes one UTF-8 sequence at s[i]; false on an invalid, overlong or surrogate encoding.
bool nextCodePoint(std::string_view s, std::size_t& i, char32_t& cp)
{
    const auto b = [&](std::size_t k)
    {
        return static_cast<unsigned char>(s[k]);
    };

    const unsigned char c = b(i);
    const int len = c < 0x80 ? 1 : (c >> 5) == 6 ? 2 : (c >> 4) == 14 ? 3 : (c >> 3) == 30 ? 4 : 0;

    if (len == 0 || i + len > s.size())
    {
        return false;
    }

    cp = len == 1 ? c : len == 2 ? (c & 0x1F) : len == 3 ? (c & 0x0F) : (c & 0x07);

    for (int k = 1; k < len; ++k)
    {
        if ((b(i + k) & 0xC0) != 0x80)
        {
            return false;
        }

        cp = (cp << 6) | (b(i + k) & 0x3F);
    }

    static constexpr char32_t minimum[] = { 0, 0, 0x80, 0x800, 0x10000 };
    if (cp < minimum[len] || cp > 0x10FFFF || (cp >= 0xD800 && cp <= 0xDFFF))
    {
        return false;
    }

    i += len;
    return true;
}

bool isXmlChar(char32_t c)
{
    return c == 0x9 || c == 0xA || c == 0xD || (c >= 0x20 && c <= 0xD7FF) || (c >= 0xE000 && c <= 0xFFFD) ||
           c >= 0x10000;
}

// Validates the whole tree before anything is written.
bool checkTree(const XmlElement& e, std::string* error)
{
    const auto fail = [error](const std::string& why)
    {
        if (error)
        {
            *error = why;
        }

        return false;
    };

    if (!Xml::isName(e.name))
    {
        return fail("'" + e.name + "' is not an XML element name");
    }

    for (const auto& [k, v] : e.attributes)
    {
        if (!Xml::isName(k))
        {
            return fail("'" + k + "' is not an XML attribute name");
        }

        if (!Xml::isText(v))
        {
            return fail("the value of " + e.name + "/@" + k + " holds a character XML cannot carry");
        }
    }

    for (std::size_t i = 0; i < e.attributes.size(); ++i)
    {
        for (std::size_t j = 0; j < i; ++j)
        {
            if (e.attributes[i].first == e.attributes[j].first)
            {
                return fail("attribute " + e.attributes[i].first + " repeated on <" + e.name + ">");
            }
        }
    }

    if (!Xml::isText(e.text))
    {
        return fail("the text of <" + e.name + "> holds a character XML cannot carry");
    }

    // a parser reads a bare carriage return in text back as a line feed, and mixed content would be re-indented
    if (e.text.find('\r') != std::string::npos)
    {
        return fail("the text of <" + e.name + "> holds a carriage return");
    }

    if (!e.text.empty() && !e.children.empty())
    {
        return fail("<" + e.name + "> has both text and child elements");
    }

    for (const XmlElement& c : e.children)
    {
        if (!checkTree(c, error))
        {
            return false;
        }
    }

    return true;
}

// pugixml's output as a string, without its stream functions (cmake/ports/pugixml leaves them out on Windows).
struct StringWriter final : pugi::xml_writer
{
    std::string text;

    void write(const void* data, std::size_t size) override { text.append(static_cast<const char*>(data), size); }
};

void build(pugi::xml_node parent, const XmlElement& e)
{
    pugi::xml_node n = parent.append_child(e.name.c_str());

    for (const auto& [k, v] : e.attributes)
    {
        n.append_attribute(k.c_str()).set_value(v.c_str());
    }

    if (!e.text.empty())
    {
        n.append_child(pugi::node_pcdata).set_value(e.text.c_str());
    }

    for (const XmlElement& c : e.children)
    {
        build(n, c);
    }
}

// pugixml keeps an unknown entity (&bogus;) as text; XML only has the five predefined ones and character references.
// Comments and CDATA sections may hold a bare '&'.
bool entitiesKnown(std::string_view d, std::string* error)
{
    for (std::size_t i = 0; i < d.size(); ++i)
    {
        const auto skip = [&](std::string_view open, std::string_view close)
        {
            if (d.substr(i, open.size()) != open)
            {
                return false;
            }

            const std::size_t end = d.find(close, i + open.size());
            i = end == std::string_view::npos ? d.size() : end + close.size() - 1;
            return true;
        };

        if (skip("<!--", "-->") || skip("<![CDATA[", "]]>") || d[i] != '&')
        {
            continue;
        }

        const std::size_t semi = d.find(';', i);
        const std::string_view name =
            semi == std::string_view::npos ? std::string_view() : d.substr(i + 1, semi - i - 1);
        const bool hex = name.size() > 2 && name[0] == '#' && name[1] == 'x' &&
                         name.find_first_not_of("0123456789abcdefABCDEF", 2) == std::string_view::npos;
        const bool dec =
            name.size() > 1 && name[0] == '#' && name.find_first_not_of("0123456789", 1) == std::string_view::npos;
        if (!(name == "amp" || name == "lt" || name == "gt" || name == "quot" || name == "apos" || hex || dec))
        {
            if (error)
            {
                *error = "unknown entity at offset " + std::to_string(i);
            }

            return false;
        }
    }

    return true;
}

// pugixml accepts a repeated attribute; XML does not, so that is checked here.
bool fromNode(const pugi::xml_node& n, XmlElement* e, std::string* error)
{
    *e = XmlElement
    {
        n.name(),
        {},
        {},
        {}
    };

    for (const pugi::xml_attribute& a : n.attributes())
    {
        if (e->attribute(a.name()))
        {
            if (error)
            {
                *error = std::string("attribute ") + a.name() + " repeated on <" + n.name() + ">";
            }

            return false;
        }

        e->attributes.emplace_back(a.name(), a.value());
    }

    for (const pugi::xml_node& c : n.children())
    {
        if (c.type() == pugi::node_pcdata || c.type() == pugi::node_cdata)
        {
            e->text += c.value();
        }

        if (c.type() != pugi::node_element)
        {
            continue;
        }

        e->children.emplace_back();

        if (!fromNode(c, &e->children.back(), error))
        {
            return false;
        }
    }

    return true;
}

} // namespace

bool Xml::isName(std::string_view s)
{
    // ASCII subset of the XML Name production: all the names Updraft writes
    if (s.empty())
    {
        return false;
    }

    const auto start = [](char c)
    {
        return (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || c == '_' || c == ':';
    };

    if (!start(s[0]))
    {
        return false;
    }

    for (const char c : s)
    {
        if (!start(c) && !(c >= '0' && c <= '9') && c != '-' && c != '.')
        {
            return false;
        }
    }

    return true;
}

bool Xml::isText(std::string_view s)
{
    for (std::size_t i = 0; i < s.size();)
    {
        char32_t cp = 0;
        if (!nextCodePoint(s, i, cp) || !isXmlChar(cp))
        {
            return false;
        }
    }

    return true;
}

std::string Xml::write(const XmlElement& root, std::string* error, std::string_view doctype)
{
    if (!checkTree(root, error))
    {
        return {};
    }

    if (!isText(doctype) || doctype.find('>') != std::string_view::npos)
    {
        if (error)
        {
            *error = "invalid DOCTYPE";
        }

        return {};
    }

    pugi::xml_document doc;
    pugi::xml_node decl = doc.append_child(pugi::node_declaration);
    decl.append_attribute("version").set_value("1.0");
    decl.append_attribute("encoding").set_value("UTF-8");

    if (!doctype.empty())
    {
        doc.append_child(pugi::node_doctype).set_value(std::string(doctype).c_str());
    }

    build(doc, root);
    StringWriter out;
    doc.save(out, "\t", pugi::format_indent, pugi::encoding_utf8);
    return out.text;
}

bool Xml::read(std::string_view document, XmlElement* root, std::string* error)
{
    if (!entitiesKnown(document, error))
    {
        return false;
    }

    pugi::xml_document doc;

    const pugi::xml_parse_result r =
        doc.load_buffer(document.data(), document.size(), pugi::parse_default, pugi::encoding_utf8);
    if (!r)
    {
        if (error)
        {
            *error = std::string(r.description()) + " at offset " + std::to_string(r.offset);
        }

        return false;
    }

    const pugi::xml_node top = doc.document_element();

    if (!top)
    {
        if (error)
        {
            *error = "no root element";
        }

        return false;
    }

    return fromNode(top, root, error);
}

} // namespace updraft::base
