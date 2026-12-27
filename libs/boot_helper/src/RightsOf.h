// +--------------------------------------------------------------------------------------------------+
// | File:        RightsOf.h                                                                          |
// | Description: This process with another account's rights for files, until this goes away.         |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include <cstdlib>
#ifndef _WIN32
#include <grp.h>
#include <pwd.h>
#include <unistd.h>
#endif
#include <cstdint>

namespace updraft::boot_helper
{

#ifndef _WIN32
// This process with another account's rights for files, until this goes away.
class RightsOf
{
public:
    explicit RightsOf(std::int64_t uid);

    ~RightsOf();

    RightsOf(const RightsOf&) = delete;
    RightsOf& operator=(const RightsOf&) = delete;

    bool ok() const { return m_ok; }

private:
    gid_t m_gid;
    bool m_changed = false;
    bool m_ok = false;
};

#endif

} // namespace updraft::boot_helper
