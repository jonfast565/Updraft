#include "updraft/fleet/PackageVersion.h"

#include <algorithm>

namespace updraft::fleet
{

namespace
{

bool digit(char c)
{
    return c >= '0' && c <= '9';
}

bool letter(char c)
{
    return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z');
}

bool wordOf(std::string_view s, std::string_view also)
{
    return !s.empty() && std::all_of(s.begin(), s.end(),
                                     [&](char c)
                                     {
                                         return digit(c) || letter(c) || also.find(c) != std::string_view::npos;
                                     });
}

// The digits at the front, without leading zeros; `s` moves past them.
std::string_view number(std::string_view* s)
{
    std::size_t n = 0;

    while (n < s->size() && digit((*s)[n]))
    {
        ++n;
    }

    std::string_view d = s->substr(0, n);
    s->remove_prefix(n);
    d.remove_prefix(std::min(d.find_first_not_of('0'), d.size()));
    return d;
}

int sign(int c)
{
    return c < 0 ? -1 : c > 0 ? 1 : 0;
}

// Numbers of any length: the longer is larger.
int compareNumbers(std::string_view a, std::string_view b)
{
    return a.size() != b.size() ? (a.size() < b.size() ? -1 : 1) : sign(a.compare(b));
}

// [epoch:]version[-release]
struct Parts
{
    std::string_view epoch, version, release;
    bool hasRelease = false;

    static std::optional<Parts> of(std::string_view s, std::string_view versionChars, std::string_view releaseChars)
    {
        if (s.empty() || s.size() > PackageVersion::kMaxLength)
        {
            return std::nullopt;
        }

        Parts p;

        if (const std::size_t colon = s.find(':'); colon != std::string_view::npos)
        {
            const std::string_view e = s.substr(0, colon);

            if (e.empty() || e.size() > 9 || !std::all_of(e.begin(), e.end(), digit))
            {
                return std::nullopt;
            }

            std::string_view rest = e;
            p.epoch = number(&rest);
            s.remove_prefix(colon + 1);
        }

        if (const std::size_t dash = s.rfind('-'); dash != std::string_view::npos)
        {
            p.release = s.substr(dash + 1);
            p.hasRelease = true;
            s = s.substr(0, dash);
        }

        p.version = s;

        if (!wordOf(p.version, versionChars) || (p.hasRelease && !wordOf(p.release, releaseChars)))
        {
            return std::nullopt;
        }

        return p;
    }
};

class Debian
{
public:
    static std::optional<Parts> parts(std::string_view s) { return Parts::of(s, ".+-~", ".+~"); }

    // dpkg's rule: the parts that are not digits by weight, the digits as numbers, in turn.
    static int compare(std::string_view a, std::string_view b)
    {
        while (!a.empty() || !b.empty())
        {
            while ((!a.empty() && !digit(a.front())) || (!b.empty() && !digit(b.front())))
            {
                const int wa = weight(a), wb = weight(b);
                if (wa != wb)
                {
                    return wa < wb ? -1 : 1;
                }

                a.remove_prefix(1); // the weights are equal, so neither is at its end
                b.remove_prefix(1);
            }

            const std::string_view na = number(&a), nb = number(&b);
            if (const int c = compareNumbers(na, nb))
            {
                return c;
            }
        }

        return 0;
    }

    static int release(const Parts& a, const Parts& b)
    {
        return compare(a.release, b.release);
    } // none is the same as "0"

private:
    // "~" sorts before the end, letters before other characters.
    static int weight(std::string_view s)
    {
        if (s.empty() || digit(s.front()))
        {
            return 0;
        }

        if (s.front() == '~')
        {
            return -1;
        }

        return letter(s.front()) ? s.front() : s.front() + 256;
    }
};

class Rpm
{
public:
    static std::optional<Parts> parts(std::string_view s) { return Parts::of(s, "._+~^", "._+~^"); }

    static int compare(std::string_view a, std::string_view b)
    {
        for (;;)
        {
            skipSeparators(&a);
            skipSeparators(&b);

            if (const auto c = marker(&a, &b, '~', 1))
            {
                if (*c)
                {
                    return *c;
                }

                continue;
            }

            if (const auto c = marker(&a, &b, '^', -1))
            {
                if (*c)
                {
                    return *c;
                }

                continue;
            }

            if (a.empty() || b.empty())
            {
                return a.empty() ? (b.empty() ? 0 : -1) : 1;
            }

            if (digit(a.front()) != digit(b.front()))
            {
                return digit(a.front()) ? 1 : -1; // a number is newer than letters
            }

            const bool numeric = digit(a.front());
            const std::string_view sa = numeric ? number(&a) : word(&a), sb = numeric ? number(&b) : word(&b);
            if (const int c = numeric ? compareNumbers(sa, sb) : sign(sa.compare(sb)))
            {
                return c;
            }
        }
    }

    // A version without a release matches any release of it, as in rpm's own comparisons.
    static int release(const Parts& a, const Parts& b)
    {
        return a.hasRelease && b.hasRelease ? compare(a.release, b.release) : 0;
    }

private:
    static void skipSeparators(std::string_view* s)
    {
        while (!s->empty() && !digit(s->front()) && !letter(s->front()) && s->front() != '~' && s->front() != '^')
        {
            s->remove_prefix(1);
        }
    }

    static std::string_view word(std::string_view* s)
    {
        std::size_t n = 0;

        while (n < s->size() && letter((*s)[n]))
        {
            ++n;
        }

        const std::string_view w = s->substr(0, n);
        s->remove_prefix(n);
        return w;
    }

    // "~" makes a version older than one without it. "^" makes it newer than one that ends there, and older than one that
    // goes on. nullopt = neither has it here; 0 = both, and both moved past it.
    static std::optional<int> marker(std::string_view* a, std::string_view* b, char m, int otherEnds)
    {
        const bool ma = !a->empty() && a->front() == m, mb = !b->empty() && b->front() == m;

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
};

template <class Order>
std::optional<int> compareAs(std::string_view a, std::string_view b)
{
    const auto pa = Order::parts(a), pb = Order::parts(b);

    if (!pa || !pb)
    {
        return std::nullopt;
    }

    if (const int c = compareNumbers(pa->epoch, pb->epoch))
    {
        return c;
    }

    if (const int c = Order::compare(pa->version, pb->version))
    {
        return c;
    }

    return Order::release(*pa, *pb);
}

} // namespace

std::optional<PackageVersion::Scheme> PackageVersion::schemeFor(std::string_view manager)
{
    if (manager == "apt")
    {
        return Scheme::Debian;
    }

    if (manager == "dnf" || manager == "yum" || manager == "zypper")
    {
        return Scheme::Rpm;
    }

    return std::nullopt;
}

bool PackageVersion::valid(Scheme s, std::string_view v)
{
    return s == Scheme::Debian ? Debian::parts(v).has_value() : Rpm::parts(v).has_value();
}

std::optional<int> PackageVersion::compare(Scheme s, std::string_view a, std::string_view b)
{
    return s == Scheme::Debian ? compareAs<Debian>(a, b) : compareAs<Rpm>(a, b);
}

} // namespace updraft::fleet
