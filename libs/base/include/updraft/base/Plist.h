// +--------------------------------------------------------------------------------------------------+
// | File:        Plist.h                                                                             |
// | Description: An Apple property list value (string, integer, boolean, array, dictionary), written |
// |              as an XML plist through base::Xml.                                                  |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/base/Export.h"

#include <cstdint>
#include <string>
#include <utility>
#include <variant>
#include <vector>

namespace updraft::base
{

struct XmlElement;

// An Apple property list value (string, integer, boolean, array, dictionary), written as an XML plist through
// base::Xml. Dictionaries keep the order their keys were added in.
class UPDRAFT_BASE_EXPORT Plist
{
public:
    using Array = std::vector<Plist>;
    using Dict = std::vector<std::pair<std::string, Plist>>;

    Plist(std::string s)
        : m_v(std::move(s))
    {}

    Plist(const char* s)
        : m_v(std::string(s))
    {}

    Plist(Array a)
        : m_v(std::move(a))
    {}

    Plist(Dict d)
        : m_v(std::move(d))
    {}

    static Plist integer(std::int64_t n);
    static Plist boolean(bool b);
    static Plist strings(const std::vector<std::string>& items);

    // The whole file, DOCTYPE included. Empty with *error when a string cannot be carried in XML.
    std::string toXml(std::string* error) const;

private:
    struct Integer
    {
        std::int64_t n;
    };

    struct Boolean
    {
        bool b;
    };

    explicit Plist(Integer n)
        : m_v(n)
    {}

    explicit Plist(Boolean b)
        : m_v(b)
    {}

    void appendTo(XmlElement& parent) const;

    std::variant<std::string, Integer, Boolean, Array, Dict> m_v;
};

} // namespace updraft::base
