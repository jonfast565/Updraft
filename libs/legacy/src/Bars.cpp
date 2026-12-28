#include "updraft/legacy/Bars.h"

#include <algorithm>
#include <charconv>
#include <cstddef>
#include <utility>

namespace updraft::legacy
{

bool Bars::working(const std::string& what)
{
    if (what.empty())
    {
        return false;
    }

    const bool other = m_text != what || m_percent != -1;

    m_text = what;
    m_percent = -1;
    return other;
}

bool Bars::progress(int percent)
{
    const int now = std::clamp(percent, -1, 100);

    return !m_text.empty() && std::exchange(m_percent, now) != now;
}

int Bars::all() const
{
    const int here = m_step.from + (m_step.to - m_step.from) * std::max(0, m_percent) / 100;

    return ((m_step.number - 1) * 100 + here) / std::max(1, m_step.of);
}

std::string Bars::said() const
{
    const std::string which =
        several() ? " (" + std::to_string(m_step.number) + " of " + std::to_string(m_step.of) + ")" : std::string();

    return m_text + which + "..." + (m_percent < 0 ? std::string() : " " + std::to_string(m_percent) + "%");
}

std::string Bars::ini() const
{
    std::string out;

    for (const int n : { m_percent, m_step.number, m_step.of, m_step.from, m_step.to })
    {
        out += std::to_string(n) + " ";
    }

    return out + m_text + "\n";
}

std::optional<Bars> Bars::read(std::string_view ini)
{
    constexpr std::size_t kMostText = 200;

    if (ini.empty() || ini.back() != '\n')
    {
        return std::nullopt;
    }

    ini.remove_suffix(1);

    int n[5] = {};

    for (int& one : n)
    {
        const auto [end, error] = std::from_chars(ini.data(), ini.data() + ini.size(), one);

        if (error != std::errc() || end == ini.data() + ini.size() || *end != ' ')
        {
            return std::nullopt;
        }

        ini.remove_prefix(std::size_t(end - ini.data()) + 1);
    }

    const auto [percent, number, of, from, to] = n;

    const bool sound = percent >= -1 && percent <= 100 && number >= 1 && number <= of && of <= 10000 && from >= 0 &&
                       from <= to && to <= 100;
    if (!sound || ini.empty() || ini.size() > kMostText || ini.find('\n') != std::string_view::npos)
    {
        return std::nullopt;
    }

    Bars bars;
    bars.m_text = ini;
    bars.m_percent = percent;
    bars.m_step = { number, of, from, to };

    return bars;
}

} // namespace updraft::legacy
