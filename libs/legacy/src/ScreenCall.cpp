#include "updraft/legacy/ScreenCall.h"

#include <cstring>

namespace updraft::legacy
{

// As many bytes as that, however they arrive.
bool ScreenCall::all(Stream& from, char* to, std::size_t count)
{
    for (std::size_t have = 0; have < count;)
    {
        const std::ptrdiff_t n = from.read(to + have, count - have);

        if (n <= 0)
        {
            return false;
        }

        have += std::size_t(n);
    }

    return true;
}

bool ScreenCall::write(Stream& to) const
{
    if (text.size() > kLongest)
    {
        return false;
    }

    std::string out;
    out += char(about);

    for (int shift = 16; shift >= 0; shift -= 8)
    {
        out += char(text.size() >> shift);
    }

    out += text;
    return to.write(out.data(), out.size());
}

std::optional<ScreenCall> ScreenCall::read(Stream& from)
{
    char head[4];

    if (!all(from, head, sizeof head) || head[0] == 0 || !std::strchr("pabhisre", head[0]))
    {
        return std::nullopt;
    }

    std::size_t size = 0;

    for (int i = 1; i < 4; ++i)
    {
        size = size << 8 | static_cast<unsigned char>(head[i]);
    }

    if (size > kLongest)
    {
        return std::nullopt;
    }

    ScreenCall call{ About(head[0]), std::string(size, 0) };

    if (!all(from, call.text.data(), size))
    {
        return std::nullopt;
    }

    return call;
}

} // namespace updraft::legacy
