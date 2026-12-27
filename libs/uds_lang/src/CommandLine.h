// +--------------------------------------------------------------------------------------------------+
// | File:        CommandLine.h                                                                       |
// | Description: A command line as it is written, and whether the next character is inside quotes:   |
// |              the state of Process::splitCommand.                                                 |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include <string>
#include <string_view>

namespace updraft::uds
{

// A command line as it is written, and whether the next character is inside quotes: the state of Process::splitCommand.
class CommandLine
{
public:
    void text(std::string_view t)
    {
        for (const char c : t)
        {
            add(c);
        }
    }

    void value(const std::string& v);

    std::string take()
    {
        if (m_empty && !m_inside && !m_out.empty())
        {
            m_out += "\"\""; // nothing but an empty value: no words at all
        }

        return std::move(m_out);
    }

private:
    static bool isSpace(char c) { return c == ' ' || c == '\t' || c == '\n' || c == '\r'; }

    static bool hasSpace(const std::string& v);

    void add(char c);

    std::string m_out;
    int m_quotes = 0; // so many just before
    bool m_inside = false;
    bool m_empty = false; // the word so far is an empty value
};

} // namespace updraft::uds
