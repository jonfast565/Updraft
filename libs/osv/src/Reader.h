// +--------------------------------------------------------------------------------------------------+
// | File:        Reader.h                                                                            |
// | Description: Reads which versions an OSV vulnerability record says are affected, saying why when |
// |              it is malformed.                                                                    |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/osv/Record.h"

namespace updraft::osv
{

class Reader
{
public:
    explicit Reader(std::string* why)
        : m_why(why)
    {}

    bool affected(const base::Json& o, Record::Affected* a) const;

    bool list(const base::Json& v, const char* what) const
    {
        return v.isNull() || v.isArray() || fail(std::string(what) + " must be a list");
    }

    bool fail(const std::string& m) const
    {
        if (m_why)
        {
            *m_why = m;
        }

        return false;
    }

private:
    bool range(const base::Json& o, Record::Affected* a) const;

    bool event(const base::Json& e, Record::Range* r) const;

    std::string* m_why;
};

} // namespace updraft::osv
