// +--------------------------------------------------------------------------------------------------+
// | File:        Parser.h                                                                            |
// | Description: Recursive-descent parser over a string_view; all state is the cursor and the        |
// |              nesting depth.                                                                      |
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

// Recursive-descent parser over a string_view; all state is the cursor and the nesting depth.
class Parser
{
public:
    Parser(std::string_view text, const Json::ParseOptions& opt)
        : m_s(text),
          m_opt(opt)
    {}

    std::optional<Json> run(std::string* err);

private:
    std::nullopt_t fail(const char* why);

    void skipSpace()
    {
        while (m_i < m_s.size() && (m_s[m_i] == ' ' || m_s[m_i] == '\t' || m_s[m_i] == '\n' || m_s[m_i] == '\r'))
        {
            ++m_i;
        }
    }

    bool eat(char c);

    bool literal(std::string_view word);

    std::optional<Json> value(int depth);

    std::optional<Json> number();

    bool digits();

    bool hex4(unsigned* out);

    static void appendUtf8(std::string& s, unsigned cp);

    // One UTF-8 sequence at the cursor: well-formed, shortest form, no surrogates, at most U+10FFFF.
    bool copyUtf8(std::string& out);

    std::optional<std::string> string();

    // One character or escape at the cursor.
    bool stringPart(std::string& out);

    bool escape(std::string& out);

    bool unicodeEscape(std::string& out);

    std::optional<Json> array(int depth);

    std::optional<Json> object(int depth);

    std::string_view m_s;
    Json::ParseOptions m_opt;
    std::size_t m_i = 0;
    std::string m_err;
    std::size_t m_errAt = 0;
};

} // namespace updraft::base
