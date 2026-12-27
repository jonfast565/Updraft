// +--------------------------------------------------------------------------------------------------+
// | File:        Key.h                                                                               |
// | Description: One key, open.                                                                      |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "Api.h"

#include <string>

namespace updraft::win9x
{

// One key, open.
class Key
{
public:
    enum class Use
    {
        Look,
        Change,
        Make
    };

    Key(const std::string& path, Use use, DWORD more);

    ~Key()
    {
        if (m_key)
        {
            Api::get().close(m_key);
        }
    }

    Key(const Key&) = delete;
    Key& operator=(const Key&) = delete;

    explicit operator bool() const { return m_key != nullptr; }

    operator HKEY() const { return m_key; }

private:
    HKEY m_key = nullptr;
};

} // namespace updraft::win9x
