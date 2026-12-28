// +--------------------------------------------------------------------------------------------------+
// | File:        Members.h                                                                           |
// | Description: Reads the members of one object and remembers the first that is not as it should    |
// |              be, or is not known.                                                                |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-28                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/base/Json.h"

#include <set>

namespace updraft::fleet
{

// Reads the members of one object and remembers the first that is not as it should be, or is not known.
class Members
{
public:
    Members(const base::Json& j, std::string name, std::string* why)
        : m_j(j),
          m_name(std::move(name)),
          m_why(why)
    {
        if (!j.isObject())
        {
            fail("must be an object");
        }
    }

    Members& flag(const char* key, bool* out);

    Members& text(const char* key, std::string* out);

    Members& number(const char* key, int* out);

    const base::Json* take(const char* key)
    {
        m_known.insert(key);

        const base::Json& one = m_j[key];

        return m_j.isObject() && !one.isNull() ? &one : nullptr;
    }

    void fail(const std::string& what)
    {
        if (m_why->empty())
        {
            *m_why = (m_name.empty() ? "" : m_name + ": ") + what;
        }
    }

    void end();

private:
    const base::Json& m_j;
    std::string m_name;
    std::string* m_why;
    std::set<std::string> m_known;
};

} // namespace updraft::fleet
