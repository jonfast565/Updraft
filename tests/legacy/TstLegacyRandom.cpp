// The random numbers of systems that have none: only once enough was gathered, and never the same twice.
#include "support/Test.h"
#include "updraft/legacy/RandomPool.h"

#include <bit>
#include <chrono>
#include <set>
#include <string>

using updraft::legacy::RandomPool;

class TstLegacyRandom
{
    static std::string some(RandomPool& p, std::size_t n = 32)
    {
        std::string s(n, '\0');
        REQUIRE(p.fill(s.data(), n));
        return s;
    }

    static std::uint64_t clock() { return std::uint64_t(std::chrono::steady_clock::now().time_since_epoch().count()); }

public:
    void givesNothingBeforeItHasEnough()
    {
        RandomPool p;
        std::string s(8, 'x');
        p.add("Tuesday, and what is known to everybody");
        REQUIRE((!p.ready() && !p.fill(s.data(), s.size())));
        UPDRAFT_COMPARE(s, std::string(8, 'x'));
        p.trust("short", 5);
        REQUIRE(!p.ready());
    }

    void aClockThatTellsNothingIsNotEnough()
    {
        RandomPool still;
        RandomPool even;
        RandomPool coarse;
        std::uint64_t t = 0;
        std::uint64_t n = 0;
        const auto clock = []
        {
            return std::uint64_t(7);
        };

        REQUIRE(!still.stir(clock));
        const auto evenClock = [&t]
        {
            return t += 100;
        };

        REQUIRE(!even.stir(evenClock)); // always the same step
        const auto coarseClock = [&n]
        {
            return ++n / 1000 * 55;
        };

        REQUIRE(!coarse.stir(coarseClock)); // now and then one tick
    }

    void aRealClockIsEnough()
    {
        RandomPool a;
        RandomPool b;
        REQUIRE((a.stir(&TstLegacyRandom::clock) && b.stir(&TstLegacyRandom::clock)));
        REQUIRE(some(a) != some(b));
    }

    void neverTheSameTwice()
    {
        const std::string seed(32, 's');
        RandomPool a;
        RandomPool b;
        a.trust(seed.data(), seed.size());
        b.trust(seed.data(), seed.size());
        UPDRAFT_COMPARE(some(a), some(b)); // it is made from what went in, and nothing else
        a.add("one more thing");
        REQUIRE(some(a) != some(b));
        std::set<std::string> seen;

        for (int i = 0; i < 1000; ++i)
        {
            seen.insert(some(a, 16));
        }

        UPDRAFT_COMPARE(seen.size(), std::size_t(1000));
        const std::string longer = some(a, 100000);
        int ones = 0;

        for (const char c : longer)
        {
            ones += std::popcount(static_cast<unsigned char>(c));
        }

        REQUIRE((ones > 397000 && ones < 403000));
    }
};

UPDRAFT_CASE(TstLegacyRandom, givesNothingBeforeItHasEnough)
UPDRAFT_CASE(TstLegacyRandom, aClockThatTellsNothingIsNotEnough)
UPDRAFT_CASE(TstLegacyRandom, aRealClockIsEnough)
UPDRAFT_CASE(TstLegacyRandom, neverTheSameTwice)
