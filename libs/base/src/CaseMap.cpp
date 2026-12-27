#include "CaseMap.h"

#include <utf8proc.h>
#include <cstdlib>

namespace updraft::base
{

char32_t CaseMap::fold(char32_t c)
{
    if (c == 0x130 || c == 0x131)
    {
        return c;
    }

    if (c == 0x1FD3)
    {
        return 0x390;
    }

    if (c == 0x1FE3)
    {
        return 0x3B0;
    }

    if (c == 0xFB05)
    {
        return 0xFB06;
    }

    return simple(simple(c, kUpperExceptions, utf8proc_toupper), kLowerExceptions, utf8proc_tolower);
}

} // namespace updraft::base
