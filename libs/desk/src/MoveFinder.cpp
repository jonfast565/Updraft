#include "MoveFinder.h"

#include <algorithm>
#include <bitset>
#include <cstring>
#include <map>
#include <unordered_map>

namespace updraft::desk
{

namespace
{

constexpr int kRun = 48;                // pixels in a run: a few letters, as two of them are found all over a page
constexpr std::size_t kMostTiles = 128; // looked at
constexpr int kMostVotes = 8192;

struct Row
{
    const std::uint8_t* at;

    std::uint64_t operator[](int x) const
    {
        std::uint32_t c;
        std::memcpy(&c, at + std::ptrdiff_t(x) * 4, 4);
        return (c & 0xFFFFFF) + 1;
    }

    static Row of(const Image& i, int y) { return { i.pixels() + std::ptrdiff_t(y) * i.stride() }; }
};

struct Base
{
    static constexpr std::uint64_t kBase = 0x9E3779B97F4A7C15ull;

    static constexpr std::uint64_t power(int n) { return n == 0 ? 1 : kBase * power(n - 1); }
};

struct Roll : Base
{
    static constexpr std::uint64_t kOut = power(kRun);
    std::uint64_t h = 0;

    void in(std::uint64_t c) { h = h * kBase + c; }

    void shift(std::uint64_t in, std::uint64_t out) { h = h * kBase + in - out * kOut; }

    static std::uint64_t of(const Row& r, int x)
    {
        Roll roll;

        for (int i = 0; i < kRun; ++i)
        {
            roll.in(r[x + i]);
        }

        return roll.h;
    }
};

// Runs worth looking for: those in which something is drawn. A plain area is found everywhere.
class Probes
{
public:
    void add(const Image& now, const Rect& t)
    {
        static constexpr int rows[] = { 32, 20, 44, 8, 56 }, columns[] = { 8, 16, 0 };
        int found = 0;
        for (const int y : rows)
        {
            for (const int x : columns)
            {
                const Row r = Row::of(now, t.y + y);

                if (found == 2 || edges(r, t.x + x) < 8)
                {
                    continue;
                }

                put(Roll::of(r, t.x + x), { t.x + x, t.y + y });
                ++found;
                break;
            }
        }
    }

    bool empty() const { return m_places.empty(); }

    const std::pair<int, int>* at(std::uint64_t h) const
    {
        if (!m_maybe[h >> 48])
        {
            return nullptr;
        }

        const auto it = m_places.find(h);
        return it == m_places.end() ? nullptr : &it->second;
    }

private:
    static int edges(const Row& r, int x)
    {
        int n = 0;

        for (int i = 1; i < kRun; ++i)
        {
            n += r[x + i] != r[x + i - 1];
        }

        return n;
    }

    void put(std::uint64_t h, std::pair<int, int> at)
    {
        m_places.emplace(h, at);
        m_maybe.set(h >> 48);
    }

    std::unordered_map<std::uint64_t, std::pair<int, int>> m_places;
    std::bitset<65536> m_maybe;
};

} // namespace

std::vector<MoveFinder::Move> MoveFinder::find(const Image& now, const Picture& before, const TileGrid& g,
                                               const std::vector<std::uint32_t>& changed)
{
    Probes probes;
    int left = g.width, top = g.height, right = 0, bottom = 0;

    const std::size_t step = std::max<std::size_t>(1, changed.size() / kMostTiles);
    for (std::size_t i = 0; i < changed.size(); ++i)
    {
        const Rect t = g.tile(changed[i]);
        left = std::min(left, t.x);
        top = std::min(top, t.y);
        right = std::max(right, t.x + t.width);
        bottom = std::max(bottom, t.y + t.height);

        if (i % step == 0 && TileGrid::whole(t))
        {
            probes.add(now, t);
        }
    }

    if (probes.empty() || right - left < kRun)
    {
        return {};
    }

    std::map<Move, int> votes;

    int cast = 0;
    for (int y = top; y < bottom && cast < kMostVotes; ++y)
    {
        const Row r = Row::of(before, y);
        Roll roll;
        roll.h = Roll::of(r, left);

        for (int x = left;; ++x)
        {
            if (const auto* at = probes.at(roll.h))
            {
                const Move m
                {
                    x - at->first,
                    y - at->second
                };

                if (m != Move{ 0, 0 })
                {
                    ++votes[m], ++cast;
                }
            }

            if (x + kRun >= right)
            {
                break;
            }

            roll.shift(r[x + kRun], r[x]);
        }
    }

    std::vector<std::pair<int, Move>> best;

    for (const auto& [m, n] : votes)
    {
        if (n >= 3)
        {
            best.emplace_back(n, m);
        }
    }

    std::sort(best.rbegin(), best.rend());
    std::vector<Move> out;

    for (std::size_t i = 0; i < std::min(best.size(), kMoves); ++i)
    {
        out.push_back(best[i].second);
    }

    return out;
}

} // namespace updraft::desk
