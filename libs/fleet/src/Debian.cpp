#include "Debian.h"

#include "Parts.h"

#include <string_view>

namespace updraft::fleet
{

int Debian::compare(std::string_view a, std::string_view b)
{
    while (!a.empty() || !b.empty())
    {
        while ((!a.empty() && !Parts::digit(a.front())) || (!b.empty() && !Parts::digit(b.front())))
        {
            const int wa = weight(a);
            const int wb = weight(b);
            if (wa != wb)
            {
                return wa < wb ? -1 : 1;
            }

            a.remove_prefix(1); // the weights are equal, so neither is at its end
            b.remove_prefix(1);
        }

        const std::string_view na = Parts::number(&a);
        const std::string_view nb = Parts::number(&b);
        if (const int c = compareNumbers(na, nb))
        {
            return c;
        }
    }

    return 0;
}

int Debian::weight(std::string_view s)
{
    if (s.empty() || Parts::digit(s.front()))
    {
        return 0;
    }

    if (s.front() == '~')
    {
        return -1;
    }

    return Parts::letter(s.front()) ? s.front() : s.front() + 256;
}

} // namespace updraft::fleet
