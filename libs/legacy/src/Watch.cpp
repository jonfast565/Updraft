#include "updraft/legacy/Watch.h"

#include "Meanwhile.h"
#include "updraft/legacy/Cli.h"
#include "updraft/legacy/Host.h"

#include <algorithm>
#include <cstdlib>

namespace updraft::legacy
{

bool Watch::wants(const std::function<bool()>& goesOn)
{
    const std::int64_t now = this->now();

    if (now >= m_nextCheck || m_cli.isDue())
    {
        return true;
    }

    return !m_off && now >= m_nextAsk && asks(goesOn);
}

// Windows' starts again after 49 days: then everything is due.
std::int64_t Watch::now()
{
    const std::int64_t now = m_host.uptimeSeconds();

    if (now < m_last)
    {
        m_nextCheck = 0;
        m_nextAsk = 0;
        m_tellAgain = 0;
    }

    return m_last = now;
}

bool Watch::isOff() const
{
    return m_off && !m_cli.plans();
}

std::string Watch::told() const
{
    return std::to_string(m_tellAgain) + " " + std::to_string(m_repeat) + " " + m_told;
}

void Watch::goOnFrom(const std::string& told)
{
    const std::size_t first = told.find(' ');
    const std::size_t second = first == std::string::npos ? first : told.find(' ', first + 1);

    if (second == std::string::npos)
    {
        return;
    }

    const std::int64_t repeat = std::strtol(told.c_str() + first, nullptr, 10);
    const std::int64_t again = std::strtol(told.c_str(), nullptr, 10);

    m_repeat = std::clamp(repeat, kRepeated, kHour);
    m_tellAgain = std::min(again, now() + m_repeat); // the computer may have started again since
    m_told = told.substr(second + 1);
}

void Watch::checked()
{
    const std::int64_t now = this->now();

    m_off = false;
    m_nextCheck = now + kHour;
    m_nextAsk = now + m_pause;
}

bool Watch::asks(const std::function<bool()>& goesOn)
{
    const std::int64_t began = m_host.uptimeSeconds();
    bool wanted = false; // by somebody here

    const auto goOn = [&]
    {
        wanted = wanted || (goesOn && !goesOn());
        return !wanted && m_host.uptimeSeconds() - began < kPatience;
    };

    Waiting waiting;

    {
        const Meanwhile meanwhile(m_host, goOn);

        waiting = m_cli.hear();
    }

    const std::int64_t now = m_host.uptimeSeconds();

    m_off = waiting.end == Waiting::End::Off;

    if (waiting.end == Waiting::End::Answered)
    {
        m_pause = pauseAfter(waiting);
    }
    else if (!wanted)
    {
        m_pause = std::min(m_pause * 2, kSeldom);
    }

    m_nextAsk = now + m_pause;
    return waiting.end == Waiting::End::Answered && isNews(waiting.what, now);
}

std::int64_t Watch::pauseAfter(const Waiting& waiting)
{
    return std::clamp(std::max(waiting.again, waiting.signing * kSlower / 1000), kOften, kSeldom);
}

// Something may wait that this computer can't take, and a check that failed has settled nothing.
bool Watch::isNews(const std::string& what, std::int64_t now)
{
    if (what.empty() || what != m_told)
    {
        m_told = what;
        m_repeat = kRepeated;
        m_tellAgain = now + m_repeat;
        return !what.empty();
    }

    if (now < m_tellAgain)
    {
        return false;
    }

    m_repeat = std::min(m_repeat * 2, kHour);
    m_tellAgain = now + m_repeat;
    return true;
}

} // namespace updraft::legacy
