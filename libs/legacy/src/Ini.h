// +--------------------------------------------------------------------------------------------------+
// | File:        Ini.h                                                                               |
// | Description: Builds INI text, section by section, with Windows line ends.                        |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/legacy/View.h"

namespace updraft::legacy
{

class Ini
{
public:
    void section(const std::string& name) { m_out += "[" + name + "]\r\n"; }

    void value(const char* key, const std::string& v) { m_out += std::string(key) + "=" + v + "\r\n"; }

    void value(const char* key, bool v) { value(key, std::string(v ? "1" : "0")); }

    void badge(const char* key, const View::Badge& b)
    {
        value(key, std::to_string(int(b.tone)) + b.text);
    } // "2Up to date"

    std::string take() { return std::move(m_out); }

private:
    std::string m_out;
};

} // namespace updraft::legacy
