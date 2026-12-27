#include "Http206.h"

#include "updraft/base/Text.h"
#include "updraft/transfer/DownloadManager.h"

#include <cstddef>
#include <optional>

namespace updraft
{

const char* Http206::stateName(DownloadManager::State s)
{
    switch (s)
    {
    case DownloadManager::State::Queued:
        return "queued";
    case DownloadManager::State::Active:
        return "active";
    case DownloadManager::State::Waiting:
        return "waiting";
    case DownloadManager::State::Done:
        return "done";
    case DownloadManager::State::Failed:
        return "failed";
    case DownloadManager::State::Cancelled:
        return "paused";
    }

    return "unknown";
}

bool Http206::hasHeader(const io::HttpResponse& r, std::string_view name)
{
    for (const auto& h : r.headers)
    {
        if (io::HttpClient::headerNameEquals(h.name, name))
        {
            return true;
        }
    }

    return false;
}

std::optional<Http206::Range> Http206::contentRange(std::string_view v)
{
    for (std::size_t at = v.find("bytes"); at != std::string_view::npos; at = v.find("bytes", at + 1))
    {
        if (auto r = rangeAt(v.substr(at + 5)))
        {
            return r;
        }
    }

    return std::nullopt;
}

bool Http206::digits(std::string_view& s, std::string* out)
{
    std::size_t n = 0;

    while (n < s.size() && s[n] >= '0' && s[n] <= '9')
    {
        ++n;
    }

    if (!n)
    {
        return false;
    }

    *out = std::string(s.substr(0, n));
    s.remove_prefix(n);
    return true;
}

std::optional<Http206::Range> Http206::rangeAt(std::string_view s)
{
    std::size_t sp = 0;

    while (sp < s.size() &&
           (s[sp] == ' ' || s[sp] == '\t' || s[sp] == '\n' || s[sp] == '\r' || s[sp] == '\f' || s[sp] == '\v'))
    {
        ++sp;
    }

    if (!sp)
    {
        return std::nullopt;
    }

    s.remove_prefix(sp);
    std::string a;
    std::string b;
    std::string c;

    if (!digits(s, &a) || s.empty() || s[0] != '-')
    {
        return std::nullopt;
    }

    s.remove_prefix(1);

    if (!digits(s, &b) || s.empty() || s[0] != '/')
    {
        return std::nullopt;
    }

    s.remove_prefix(1);
    Range r;

    if (!base::Text::toInt64(a, &r.first))
    {
        r.first = -1;
    }

    if (!s.empty() && s[0] == '*')
    {
        return r;
    }

    if (!digits(s, &c))
    {
        return std::nullopt;
    }

    if (!base::Text::toInt64(c, &r.length))
    {
        r.length = 0;
    }

    return r;
}

} // namespace updraft
