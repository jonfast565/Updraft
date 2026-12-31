#include "Access.h"

#include "updraft/base/Json.h"
#include "updraft/base/Text.h"
#include "updraft/uds/Files.h"

namespace updraft::agent
{

uds::Files::Rights Access::wanted(Readers who, const base::Json& now)
{
    uds::Files::Rights rights = of(now);

    if (kWindows)
    {
        if (who != Readers::AsItIs)
        {
            rights.label = who == Readers::Admins ? kAdmins : kEveryone;
        }

        return rights;
    }

    if (rights.mode < 0)
    {
        rights.mode = 0644;
    }

    if (who == Readers::Everyone)
    {
        rights.mode |= 0444;
    }

    if (who == Readers::Admins)
    {
        rights.mode = 0600;
        rights.owner = rights.group = uds::Files::guarded() ? 0 : -1;
    }

    return rights;
}

bool Access::fits(Readers who, const base::Json& now)
{
    if (who == Readers::AsItIs)
    {
        return true;
    }

    const uds::Files::Rights is = of(now);
    const uds::Files::Rights be = wanted(who, now);

    // Windows writes an access list its own way, so ours is known by what was asked for: SYSTEM, administrators
    // and, or not, everyone else.
    if (kWindows)
    {
        return base::Text::contains(list(is.label), "D:P") &&
               base::Text::contains(list(is.label), ";;;BU)") == (who == Readers::Everyone);
    }

    return who == Readers::Everyone ? (is.mode & 0444) == 0444
                                    : (is.mode & 077) == 0 && (be.owner < 0 || is.owner == be.owner);
}

} // namespace updraft::agent
