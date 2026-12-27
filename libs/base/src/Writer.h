// +--------------------------------------------------------------------------------------------------+
// | File:        Writer.h                                                                            |
// | Description: Serializer: appends to one string.                                                  |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/base/Json.h"

#include <cctype>
#include <cmath>
#include <cstdio>
#include <cstdlib>

namespace updraft::base
{

// Serializer: appends to one string.
class Writer
{
public:
    Writer(std::string& out, int indent, bool openEmpty = false)
        : m_out(out),
          m_indent(indent),
          m_openEmpty(openEmpty)
    {}

    void write(const Json& v, int level);

private:
    void newline(int level);

    void number(double d);

    static const char* shortEscape(unsigned char c); // null for a character that has none

    void string(const std::string& s);

    void array(const Json::Array& a, int level);

    void object(const Json::Object& o, int level);

    std::string& m_out;
    int m_indent;
    bool m_openEmpty;
};

} // namespace updraft::base
