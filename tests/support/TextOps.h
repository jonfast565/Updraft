#pragma once
// String operations the suites use whose standard spelling would change behaviour: out-of-range positions give an
// empty string instead of throwing, a failed number parse gives 0, and doubles print as QString::number does.
#include "updraft/base/Text.h"

#include <cstdint>
#include <cstdio>
#include <string>
#include <string_view>

namespace updraft::test {

class TextOps {
public:
    // The n bytes from pos (to the end when n < 0); empty when pos is past the end.
    static std::string mid(std::string_view s, std::int64_t pos, std::int64_t n = -1)
    {
        if (pos < 0 || std::size_t(pos) >= s.size()) return {};
        return std::string(s.substr(std::size_t(pos), n < 0 ? std::string_view::npos : std::size_t(n)));
    }

    // The integer s spells (surrounding ASCII spaces allowed), or 0; *ok says which.
    static std::int64_t toInt(std::string_view s, bool *ok = nullptr, int base = 10)
    {
        std::int64_t v = 0;
        const bool good = base::Text::toInt64(base::Text::trimmed(s), &v, base);
        if (ok) *ok = good;
        return good ? v : 0;
    }

    // %g with six significant digits.
    static std::string number(double v)
    {
        char buf[64];
        std::snprintf(buf, sizeof buf, "%g", v);
        return buf;
    }
};

} // namespace updraft::test
