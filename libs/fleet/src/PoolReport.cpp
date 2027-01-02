#include "updraft/fleet/PoolReport.h"

#include "updraft/base/Text.h"
#include "updraft/base/Time.h"

#include <algorithm>
#include <array>
#include <map>
#include <vector>

namespace updraft::fleet
{

using base::Text;

namespace
{

constexpr std::int64_t kMostCount = 999'999'999; // so that the whole text stays within the 120 characters of a fact

// In the order they are told: "vms=0/1/2/0/3".
constexpr std::array kCounts
{
    &PoolReport::starting, &PoolReport::waiting, &PoolReport::working, &PoolReport::leaving, &PoolReport::most
};

} // namespace

bool PoolReport::isWord(std::string_view text)
{
    const auto good = [](char c)
    {
        return (c >= 'a' && c <= 'z') || c == '-';
    };

    return text.size() <= 20 && std::ranges::all_of(text, good);
}

bool PoolReport::readNumber(const std::string& text, std::int64_t most, std::int64_t* out)
{
    return Text::toInt64(text, out) && *out >= 0 && *out <= most;
}

std::string PoolReport::wordsFor(std::string_view code, const std::map<std::string_view, const char*>& all)
{
    const auto it = all.find(code);

    return it == all.end() ? std::string() : it->second;
}

std::string PoolReport::toText() const
{
    std::string out = "state=" + state;

    if (!last.empty())
    {
        out += " last=" + last + " at=" + at;
    }

    std::vector<std::string> counts;

    for (const auto count : kCounts)
    {
        counts.push_back(std::to_string(this->*count));
    }

    return out + " vms=" + Text::join(counts, "/") + " done=" + std::to_string(std::min(done, kMostCount)) +
           " failed=" + std::to_string(std::min(failed, kMostCount));
}

std::optional<PoolReport> PoolReport::fromText(std::string_view text)
{
    std::map<std::string, std::string> fields;

    for (const std::string& part : Text::split(std::string(text), ' '))
    {
        const std::size_t at = part.find('=');
        if (at == std::string::npos || !fields.emplace(part.substr(0, at), part.substr(at + 1)).second)
        {
            return std::nullopt;
        }
    }

    PoolReport out;
    out.state = fields["state"];
    out.last = fields["last"];
    out.at = fields["at"];
    const std::vector<std::string> counts = Text::split(fields["vms"], '/');

    if (counts.size() != kCounts.size())
    {
        return std::nullopt;
    }

    for (std::size_t i = 0; i < counts.size(); ++i)
    {
        std::int64_t number = 0;

        if (!readNumber(counts[i], 1000, &number))
        {
            return std::nullopt;
        }

        out.*kCounts[i] = int(number);
    }

    const bool whole = !out.state.empty() && isWord(out.state) && isWord(out.last) &&
                       out.last.empty() == out.at.empty() && (out.at.empty() || base::Time::parseOwn(out.at)) &&
                       readNumber(fields["done"], kMostCount, &out.done) &&
                       readNumber(fields["failed"], kMostCount, &out.failed);

    return whole ? std::optional(out) : std::nullopt;
}

std::string PoolReport::stateReason(std::string_view state)
{
    static const std::map<std::string_view, const char*> all
    {
        {
            "paused",
            "Paused"
        },
        {
            "stopped",
            "Stopped after three failures in a row"
        },
        {
            "disk",
            "Too little free disk space for another VM"
        },
        {
            "host",
            "The Proxmox server doesn't answer"
        },
        {
            "github",
            "GitHub doesn't answer, or asks for a pause"
        },
        {
            "key",
            "This machine has no GitHub App (updraftd github-setup)"
        },
        {
            "record",
            "The record of its VMs can't be read, so nothing is made or deleted"
        }
    };

    return wordsFor(state, all);
}

std::string PoolReport::failureText(std::string_view code)
{
    static const std::map<std::string_view, const char*> all
    {
        {
            "copy",
            "The template could not be copied"
        },
        {
            "start",
            "A VM was gone before it had started"
        },
        {
            "guest-silent",
            "The guest agent in a new VM didn't answer within 10 minutes"
        },
        {
            "registration",
            "GitHub refused to register a runner"
        },
        {
            "handover",
            "The registration could not be written into the VM"
        },
        {
            "runner-ended",
            "A VM shut down without taking a job"
        },
        {
            "overran",
            "A job took longer than allowed and was ended"
        }
    };

    return wordsFor(code, all);
}

} // namespace updraft::fleet
