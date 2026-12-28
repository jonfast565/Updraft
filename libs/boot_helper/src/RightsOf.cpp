#include "RightsOf.h"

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
RightsOf::RightsOf(std::int64_t uid)
    : m_gid(::getegid())
{
    const passwd* otherPasswd = ::getpwuid(uid_t(uid));

    if (!otherPasswd)
    {
        return;
    }

    const gid_t gid = otherPasswd->pw_gid;

    m_changed = true;
    m_ok = ::setgroups(1, &gid) == 0 && ::setegid(gid) == 0 && ::seteuid(uid_t(uid)) == 0;
}

RightsOf::~RightsOf()
{
    if (!m_changed)
    {
        return;
    }

    // Root's other groups are not put back: setup needs none, and a Mac's root is in more than setgroups() takes.
    // Going on with half of the rights would be worse than ending here.
    if (::seteuid(0) != 0 || ::setegid(m_gid) != 0 || ::setgroups(1, &m_gid) != 0)
    {
        std::abort();
    }
}

#endif

} // namespace updraft::boot_helper
