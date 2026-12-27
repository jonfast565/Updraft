// +--------------------------------------------------------------------------------------------------+
// | File:        EntryReader.h                                                                       |
// | Description: Reads one entry as it is written: which keys belong to its operation, and what kind |
// |              of value each has.                                                                  |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/base/Json.h"
#include "updraft/fleet/VmEntry.h"
#include "updraft/fleet/VmSpec.h"

#include <algorithm>

namespace updraft::fleet
{

// Reads one entry as it is written: which keys belong to its operation, and what kind of value each has. What a value
// may be is Vms::check's to say, so a form and the parser agree.
class EntryReader
{
public:
    static bool refuse(std::string* why, const std::string& msg)
    {
        if (why)
        {
            *why = msg;
        }

        return false;
    }

    static bool oneOf(const std::vector<std::string>& list, const std::string& s)
    {
        return std::find(list.begin(), list.end(), s) != list.end();
    }

public:
    EntryReader(const base::Json& e, std::string at)
        : m_e(e),
          m_at(std::move(at))
    {}

    bool read(VmEntry* out, std::string* why);

private:
    bool only(const std::vector<std::string>& keys, const char* because, std::string* why) const;

    bool create(VmEntry* out, std::string* why) const;

    static VmSpec spec(const base::Json& s);

    // What is no whole number, or too large for one, becomes a value no field may have.
    static void number(const base::Json& s, const char* key, int* out);

    const base::Json& m_e;
    std::string m_at;
};

} // namespace updraft::fleet
