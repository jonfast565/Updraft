#include "updraft/results/LineDiff.h"

#include "updraft/base/Text.h"

#include <cstdint>

namespace updraft::results
{

namespace
{

using Kind = LineDiff::Kind;
using Lines = std::vector<std::string>;

Lines split(std::string_view s)
{
    Lines l = base::Text::split(s, '\n');

    if (!l.empty() && l.back().empty())
    {
        l.pop_back(); // the last line's own end
    }

    return l;
}

// The longest common subsequence of the two middles, by the usual table.
void middle(const Lines& a, std::size_t a0, std::size_t a1, const Lines& b, std::size_t b0, std::size_t b1,
            std::vector<LineDiff::Line>* out)
{
    const std::size_t n = a1 - a0;
    const std::size_t m = b1 - b0;
    if (n + m <= LineDiff::kMaxMiddle && n > 0 && m > 0)
    {
        std::vector<std::uint16_t> t((n + 1) * (m + 1), 0);
        const auto at = [&](std::size_t i, std::size_t j) -> std::uint16_t&
        {
            return t[i * (m + 1) + j];
        };

        for (std::size_t i = n; i-- > 0;)
        {
            for (std::size_t j = m; j-- > 0;)
            {
                at(i, j) =
                    a[a0 + i] == b[b0 + j] ? std::uint16_t(at(i + 1, j + 1) + 1) : std::max(at(i + 1, j), at(i, j + 1));
            }
        }

        std::size_t i = 0;
        std::size_t j = 0;

        while (i < n && j < m)
        {
            if (a[a0 + i] == b[b0 + j])
            {
                out->push_back({ Kind::Same, a[a0 + i] });
                ++i;
                ++j;
            }
            else if (at(i + 1, j) >= at(i, j + 1))
            {
                out->push_back({ Kind::Removed, a[a0 + i++] });
            }
            else
            {
                out->push_back({ Kind::Added, b[b0 + j++] });
            }
        }

        a0 += i;
        b0 += j;
    }

    for (; a0 < a1; ++a0)
    {
        out->push_back({ Kind::Removed, a[a0] });
    }

    for (; b0 < b1; ++b0)
    {
        out->push_back({ Kind::Added, b[b0] });
    }
}

} // namespace

std::vector<LineDiff::Line> LineDiff::between(std::string_view from, std::string_view to)
{
    const Lines a = split(from);
    const Lines b = split(to);
    std::size_t head = 0;
    std::size_t tail = 0;

    while (head < a.size() && head < b.size() && a[head] == b[head])
    {
        ++head;
    }

    while (tail < a.size() - head && tail < b.size() - head && a[a.size() - 1 - tail] == b[b.size() - 1 - tail])
    {
        ++tail;
    }

    std::vector<Line> out;

    for (std::size_t i = 0; i < head; ++i)
    {
        out.push_back({ Kind::Same, a[i] });
    }

    middle(a, head, a.size() - tail, b, head, b.size() - tail, &out);

    for (std::size_t i = a.size() - tail; i < a.size(); ++i)
    {
        out.push_back({ Kind::Same, a[i] });
    }

    return out;
}

std::string LineDiff::text(const std::vector<Line>& lines, int context)
{
    std::vector<char> keep(lines.size(), 0);

    for (std::size_t i = 0; i < lines.size(); ++i)
    {
        if (lines[i].kind == Kind::Same)
        {
            continue;
        }

        const std::size_t from = i > std::size_t(context) ? i - std::size_t(context) : 0;
        const std::size_t to = std::min(lines.size(), i + std::size_t(context) + 1);
        for (std::size_t k = from; k < to; ++k)
        {
            keep[k] = 1;
        }
    }

    std::string out;

    for (std::size_t i = 0; i < lines.size(); ++i)
    {
        if (!keep[i])
        {
            if (i == 0 || keep[i - 1])
            {
                out += "…\n";
            }

            continue;
        }

        out += lines[i].kind == Kind::Same ? ' ' : lines[i].kind == Kind::Removed ? '-' : '+';
        out += lines[i].text + "\n";
    }

    return out;
}

} // namespace updraft::results
