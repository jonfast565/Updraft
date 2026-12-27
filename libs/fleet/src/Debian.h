// +--------------------------------------------------------------------------------------------------+
// | File:        Debian.h                                                                            |
// | Description: Compares package versions as Debian's dpkg orders them.                             |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "Parts.h"

#include <optional>
#include <string_view>

namespace updraft::fleet
{

class Debian
{
public:
    static int sign(int c) { return c < 0 ? -1 : c > 0 ? 1 : 0; }

    // Numbers of any length: the longer is larger.
    static int compareNumbers(std::string_view a, std::string_view b)
    {
        return a.size() != b.size() ? (a.size() < b.size() ? -1 : 1) : sign(a.compare(b));
    }

public:
    static std::optional<Parts> parts(std::string_view s) { return Parts::of(s, ".+-~", ".+~"); }

    // dpkg's rule: the parts that are not digits by weight, the digits as numbers, in turn.
    static int compare(std::string_view a, std::string_view b);

    static int release(const Parts& a, const Parts& b)
    {
        return compare(a.release, b.release);
    } // none is the same as "0"

private:
    // "~" sorts before the end, letters before other characters.
    static int weight(std::string_view s);
    // The parts up to the next digit of each, and moves past them while they are the same.
    static int compareText(std::string_view* a, std::string_view* b);
};

} // namespace updraft::fleet
