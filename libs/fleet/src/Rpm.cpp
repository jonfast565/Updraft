#include "Rpm.h"

#include "Debian.h"
#include "Parts.h"

namespace updraft::fleet
{

int Rpm::compare(std::string_view a, std::string_view b)
{
    for (;;)
    {
        skipSeparators(&a);
        skipSeparators(&b);

        if (const auto currentMarker = marker(&a, &b, '~', 1))
        {
            if (*currentMarker)
            {
                return *currentMarker;
            }

            continue;
        }

        if (const auto currentMarker = marker(&a, &b, '^', -1))
        {
            if (*currentMarker)
            {
                return *currentMarker;
            }

            continue;
        }

        if (a.empty() || b.empty())
        {
            return a.empty() ? (b.empty() ? 0 : -1) : 1;
        }

        if (Parts::digit(a.front()) != Parts::digit(b.front()))
        {
            return Parts::digit(a.front()) ? 1 : -1; // a number is newer than letters
        }

        const bool numeric = Parts::digit(a.front());
        const std::string_view sa = numeric ? Parts::number(&a) : word(&a);
        const std::string_view sb = numeric ? Parts::number(&b) : word(&b);
        if (const int c = numeric ? Debian::compareNumbers(sa, sb) : Debian::sign(sa.compare(sb)))
        {
            return c;
        }
    }
}

std::string_view Rpm::word(std::string_view* s)
{
    std::size_t n = 0;

    while (n < s->size() && Parts::letter((*s)[n]))
    {
        ++n;
    }

    const std::string_view part = s->substr(0, n);
    s->remove_prefix(n);
    return part;
}

std::optional<int> Rpm::marker(std::string_view* a, std::string_view* b, char m, int otherEnds)
{
    const bool ma = !a->empty() && a->front() == m;
    const bool mb = !b->empty() && b->front() == m;

    if (!ma && !mb)
    {
        return std::nullopt;
    }

    if (!ma)
    {
        return a->empty() ? otherEnds : 1;
    }

    if (!mb)
    {
        return b->empty() ? -otherEnds : -1;
    }

    a->remove_prefix(1);
    b->remove_prefix(1);
    return 0;
}

} // namespace updraft::fleet
