// +--------------------------------------------------------------------------------------------------+
// | File:        Rpm.h                                                                               |
// | Description: Compares package versions as rpm orders them.                                       |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "Parts.h"

namespace updraft::fleet
{

class Rpm
{
public:
    static std::optional<Parts> parts(std::string_view s) { return Parts::of(s, "._+~^", "._+~^"); }

    static int compare(std::string_view a, std::string_view b);

    // A version without a release matches any release of it, as in rpm's own comparisons.
    static int release(const Parts& a, const Parts& b)
    {
        return a.hasRelease && b.hasRelease ? compare(a.release, b.release) : 0;
    }

private:
    static void skipSeparators(std::string_view* s)
    {
        while (!s->empty() && !Parts::digit(s->front()) && !Parts::letter(s->front()) && s->front() != '~' &&
               s->front() != '^')
        {
            s->remove_prefix(1);
        }
    }

    static std::string_view word(std::string_view* s);

    // "~" makes a version older than one without it. "^" makes it newer than one that ends there, and older than one
    // that goes on. nullopt = neither has it here; 0 = both, and both moved past it.
    static std::optional<int> marker(std::string_view* a, std::string_view* b, char m, int otherEnds);
    static std::optional<int> markers(std::string_view* a, std::string_view* b); // the same for both, "~" first
};

} // namespace updraft::fleet
