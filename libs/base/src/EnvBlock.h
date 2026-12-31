// +--------------------------------------------------------------------------------------------------+
// | File:        EnvBlock.h                                                                          |
// | Description: The block a child gets: POSIX "NAME=value" pointers ending in null; Windows one     |
// |              UTF-16 string of them, double-null ended.                                           |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/base/Environment.h"
#include "updraft/base/Fs.h"

#include <string>
#include <vector>

#ifndef _WIN32
extern "C" char** environ;
#endif
namespace updraft::base
{

// The block a child gets: POSIX "NAME=value" pointers ending in null; Windows one UTF-16 string of them, double-null
// ended.
class EnvBlock
{
public:
    explicit EnvBlock(const Environment* env);
#ifdef _WIN32
    void* windows()
    {
        if (m_ptrs.empty())
        {
            return nullptr;
        }

        for (const std::string& e : m_entries)
        {
            m_wide += Fs::path(e).wstring();
            m_wide.push_back(L'\0');
        }

        m_wide.push_back(L'\0');

        if (m_entries.empty())
        {
            m_wide.push_back(L'\0');
        }

        return m_wide.data();
    }
#else
    char** posix() { return m_ptrs.empty() ? environ : m_ptrs.data(); }
#endif
private:
    std::vector<std::string> m_entries;
    std::vector<char*> m_ptrs;
#ifdef _WIN32
    std::wstring m_wide;
#endif
};

} // namespace updraft::base
