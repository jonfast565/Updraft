#include "updraft/mail/Message.h"

#include "updraft/base/Crypto.h"
#include "updraft/base/Text.h"

#include <algorithm>
#include <cstdio>

namespace updraft::mail
{

using base::Text;

// A word may have 75 characters, 45 bytes of text at most, and never ends within a character.
std::string Message::header(std::string_view text)
{
    std::string line;

    for (const char c : text)
    {
        line += static_cast<unsigned char>(c) < 0x20 || c == 0x7f ? ' ' : c;
    }

    line = Text::trimmed(line);

    const bool plain = std::all_of(line.begin(), line.end(),
                                   [](char c)
                                   {
                                       return static_cast<unsigned char>(c) < 0x80;
                                   });
    if (plain && line.size() <= 200 && !Text::contains(line, "=?"))
    {
        return line;
    }

    std::string out;

    for (std::size_t at = 0; at < line.size();)
    {
        std::size_t end = std::min(line.size(), at + 45);

        while (end < line.size() && end > at + 1 && (static_cast<unsigned char>(line[end]) & 0xc0) == 0x80)
        {
            --end;
        }

        out +=
            (out.empty() ? "=?UTF-8?B?" : "\r\n =?UTF-8?B?") + base::Crypto::toBase64(line.substr(at, end - at)) + "?=";
        at = end;
    }

    return out;
}

// By hand, because strftime uses the names of the system's language.
std::string Message::dateHeader(base::TimePoint t)
{
    static constexpr const char* kDays[] = { "Sun", "Mon", "Tue", "Wed", "Thu", "Fri", "Sat" };

    static constexpr const char* kMonths[] =
    {
        "Jan", "Feb", "Mar", "Apr", "May", "Jun", "Jul", "Aug", "Sep", "Oct", "Nov", "Dec"
    };

    const auto day = std::chrono::floor<std::chrono::days>(t);
    const std::chrono::year_month_day d(day);
    const std::chrono::hh_mm_ss<std::chrono::seconds> at(std::chrono::floor<std::chrono::seconds>(t - day));
    char out[64];
    std::snprintf(out, sizeof out, "%s, %02u %s %04d %02d:%02d:%02d +0000",
                  kDays[std::chrono::weekday(day).c_encoding()], unsigned(d.day()), kMonths[unsigned(d.month()) - 1],
                  int(d.year()), int(at.hours().count()), int(at.minutes().count()), int(at.seconds().count()));
    return out;
}

std::vector<std::string> Message::headers() const
{
    std::vector<std::string> out
    {
        "Date: " + dateHeader(date), "From: Updraft <" + from + ">", "To: " + Text::join(to, ",\r\n "),
        "Subject: " + header(subject)
    };

    if (!id.empty())
    {
        out.push_back("Message-ID: " + header(id));
    }

    if (automatic)
    {
        out.push_back("Auto-Submitted: auto-generated");
    }

    return out;
}

} // namespace updraft::mail
