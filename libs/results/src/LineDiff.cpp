#include "updraft/results/LineDiff.h"

#include "updraft/base/Text.h"

#include <algorithm>
#include <cstdint>

namespace updraft::results
{

namespace
{

using Lines = std::vector<std::string>;

Lines split(std::string_view s)
{
    Lines lines = base::Text::split(s, '\n');

    if (!lines.empty() && lines.back().empty())
    {
        lines.pop_back(); // the last line's own end
    }

    return lines;
}

} // namespace

std::vector<LineDiff::Line> LineDiff::between(std::string_view from, std::string_view to)
{
    const Lines lines = split(from);
    const Lines parts = split(to);
    std::size_t head = 0;
    std::size_t tail = 0;

    while (head < lines.size() && head < parts.size() && lines[head] == parts[head])
    {
        ++head;
    }

    while (tail < lines.size() - head && tail < parts.size() - head &&
           lines[lines.size() - 1 - tail] == parts[parts.size() - 1 - tail])
    {
        ++tail;
    }

    std::vector<Line> out;

    for (std::size_t i = 0; i < head; ++i)
    {
        out.push_back({ Kind::Same, lines[i] });
    }

    addMiddle(std::span(lines).subspan(head, lines.size() - tail - head),
              std::span(parts).subspan(head, parts.size() - tail - head), &out);

    for (std::size_t i = lines.size() - tail; i < lines.size(); ++i)
    {
        out.push_back({ Kind::Same, lines[i] });
    }

    return out;
}

void LineDiff::addMiddle(std::span<const std::string> from, std::span<const std::string> to, std::vector<Line>* out)
{
    std::size_t i = 0;
    std::size_t j = 0;

    if (from.size() + to.size() <= kMaxMiddle && !from.empty() && !to.empty())
    {
        lineUp(from, to, &i, &j, out);
    }

    for (; i < from.size(); ++i)
    {
        out->push_back({ Kind::Removed, from[i] });
    }

    for (; j < to.size(); ++j)
    {
        out->push_back({ Kind::Added, to[j] });
    }
}

// The longest common subsequence of the two middles, by the usual table.
void LineDiff::lineUp(std::span<const std::string> from, std::span<const std::string> to, std::size_t* fromDone,
                      std::size_t* toDone, std::vector<Line>* out)
{
    const std::size_t n = from.size();
    const std::size_t m = to.size();
    std::vector<std::uint16_t> list((n + 1) * (m + 1), 0);

    const auto at = [&](std::size_t row, std::size_t column) -> std::uint16_t&
    {
        return list[row * (m + 1) + column];
    };

    for (std::size_t i = n; i-- > 0;)
    {
        for (std::size_t j = m; j-- > 0;)
        {
            at(i, j) = from[i] == to[j] ? std::uint16_t(at(i + 1, j + 1) + 1) : std::max(at(i + 1, j), at(i, j + 1));
        }
    }

    std::size_t i = 0;
    std::size_t j = 0;

    while (i < n && j < m)
    {
        if (from[i] == to[j])
        {
            out->push_back({ Kind::Same, from[i] });
            ++i;
            ++j;
        }
        else if (at(i + 1, j) >= at(i, j + 1))
        {
            out->push_back({ Kind::Removed, from[i++] });
        }
        else
        {
            out->push_back({ Kind::Added, to[j++] });
        }
    }

    *fromDone = i;
    *toDone = j;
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
        if (!keep[i] && (i == 0 || keep[i - 1]))
        {
            out += "…\n";
        }

        if (!keep[i])
        {
            continue;
        }

        out += lines[i].kind == Kind::Same ? ' ' : lines[i].kind == Kind::Removed ? '-' : '+';
        out += lines[i].text + "\n";
    }

    return out;
}

} // namespace updraft::results
