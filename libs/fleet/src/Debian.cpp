#include "Debian.h"

#include "Parts.h"

#include <string_view>

namespace updraft::fleet
{

int Debian::compareText(std::string_view* a, std::string_view* b)
{
    while ((!a->empty() && !Parts::digit(a->front())) || (!b->empty() && !Parts::digit(b->front())))
    {
        const int weightA = weight(*a);
        const int weightB = weight(*b);
        if (weightA != weightB)
        {
            return weightA < weightB ? -1 : 1;
        }

        a->remove_prefix(1); // the weights are equal, so neither is at its end
        b->remove_prefix(1);
    }

    return 0;
}

int Debian::compare(std::string_view a, std::string_view b)
{
    while (!a.empty() || !b.empty())
    {
        if (const int order = compareText(&a, &b))
        {
            return order;
        }

        const std::string_view numberA = Parts::number(&a);
        const std::string_view numberB = Parts::number(&b);
        if (const int order = compareNumbers(numberA, numberB))
        {
            return order;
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
