#include "updraft/machine_facts/NetworkCard.h"

#include "system/FactSource.h"

#include "updraft/fleet/Wake.h"

#include <algorithm>
#include <set>
#include <tuple>

namespace updraft::agent
{

std::vector<NetworkCard> NetworkCard::usable(std::vector<NetworkCard> cards)
{
    const auto matches = [](const NetworkCard& c)
    {
        return !fleet::Wake::validMac(c.mac);
    };

    std::erase_if(cards, matches);

    std::set<std::string> seen; // a bridge or a team of cards can share one

    const auto has = [&](const NetworkCard& c)
    {
        return !seen.insert(c.mac).second;
    };

    std::erase_if(cards, has);

    // when there are too many to report, the ones in use now, and then the first built in (en0 before en9), are kept
    const auto isBefore = [](const NetworkCard& a, const NetworkCard& b)
    {
        return std::tuple(a.address.empty(), a.name.size(), a.name) <
               std::tuple(b.address.empty(), b.name.size(), b.name);
    };

    std::ranges::stable_sort(cards, isBefore);

    if (cards.size() > NetworkCard::kMaxCards)
    {
        cards.resize(NetworkCard::kMaxCards);
    }

    return cards;
}

std::vector<NetworkCard> NetworkCard::all()
{
    return usable(FactSource::here().cards());
}

} // namespace updraft::agent
