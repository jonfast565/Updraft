// +--------------------------------------------------------------------------------------------------+
// | File:        Twins.h                                                                             |
// | Description: Two identical trees, one per implementation, and a snapshot to compare them.        |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "support/TempDir.h"

#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>
#include <string>

namespace reference
{

using namespace updraft;

} // namespace reference

// Two identical trees, one per implementation, and a snapshot to compare them.
class Twins
{
public:
    Twins()
    {
        for (::updraft::test::TempDir* d : { &m_a, &m_b })
        {
            build(d->path());
        }
    }

    std::string a(const std::string& rel) const { return m_a.path() + '/' + rel; }

    std::string b(const std::string& rel) const { return (m_b.path() + '/' + rel); }

private:
    static void put(const std::string& p, const std::string& data, int mode);

    static void build(const std::string& r);

    ::updraft::test::TempDir m_a, m_b;
};
