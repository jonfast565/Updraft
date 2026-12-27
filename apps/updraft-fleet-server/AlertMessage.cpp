#include "AlertMessage.h"

#include "updraft/base/Crypto.h"
#include "updraft/base/LocalTime.h"

#include <algorithm>
#include <cstdio>

using updraft::base::Json;
using updraft::base::Time;
using updraft::base::TimePoint;
using updraft::mail::Message;

std::string AlertMessage::clock(const std::string& iso)
{
    const auto t = Time::parseIso(iso);

    if (!t)
    {
        return iso;
    }

    const auto l = updraft::base::LocalTime::fromUtc(*t);
    char out[40];
    std::snprintf(out, sizeof out, "%04d-%02d-%02d %02d:%02d", l.year, l.month, l.day, l.hour, l.minute);
    return out;
}

std::string AlertMessage::subject() const
{
    if (m_lines.size() == 1)
    {
        const Line& l = m_lines[0];
        return std::string("Updraft: ") + (l.alert.ended.empty() ? "" : "Over: ") + l.machine + ": " + l.title;
    }

    const auto over = std::count_if(m_lines.begin(), m_lines.end(),
                                    [](const Line& l)
                                    {
                                        return !l.alert.ended.empty();
                                    });
    const auto fresh = std::ptrdiff_t(m_lines.size()) - over;

    if (fresh == 0)
    {
        return "Updraft: " + std::to_string(over) + " alerts over";
    }

    return "Updraft: " + std::to_string(fresh) + (fresh == 1 ? " new alert" : " new alerts") +
           (over ? ", " + std::to_string(over) + " over" : "");
}

std::string AlertMessage::section(const char* heading, bool ended) const
{
    std::string out;
    std::size_t n = 0;

    for (const Line& l : m_lines)
    {
        if (l.alert.ended.empty() == ended || ++n > kMostLines)
        {
            continue;
        }

        out +=
            "- " + l.machine + ": " + l.title + (l.alert.evidence.empty() ? "" : " (" + l.alert.evidence + ")") + ", ";
        out += (ended ? "" : "since ") + clock(l.alert.since) + (ended ? " to " + clock(l.alert.ended) : "") + "\n";
    }

    if (n > kMostLines)
    {
        out += "- and " + std::to_string(n - kMostLines) + " more\n";
    }

    return n ? std::string(heading) + "\n" + out + "\n" : out;
}

Message AlertMessage::to(const updraft::fleet::AlertSettings& s, TimePoint now)
{
    Message m;
    m.from = s.mail.from;
    m.to = s.mail.to;
    m.date = now;
    m.id = "<" + updraft::base::Crypto::toHex(updraft::base::Crypto::randomBytes(16)) +
           s.mail.from.substr(std::min(s.mail.from.size(), s.mail.from.find('@'))) + ">";
    return m;
}

Message AlertMessage::mail(const updraft::fleet::AlertSettings& s, TimePoint now) const
{
    Message m = to(s, now);
    m.subject = subject();
    m.text = section("New", false) + section("Over", true) + "Open now: " + std::to_string(m_open) + "\n";
    return m;
}

std::string AlertMessage::body(TimePoint now) const
{
    Json fresh = Json::Array{}, over = Json::Array{};

    for (const Line& l : m_lines)
    {
        Json o = Json()
                     .set("id", l.alert.id)
                     .set("kind", l.alert.rule.empty()                          ? "no-contact"
                                  : l.alert.rule.find(':') != std::string::npos ? "event"
                                                                                : "rule")
                     .set("title", l.title)
                     .set("machine", l.alert.machine)
                     .set("name", l.machine)
                     .set("since", l.alert.since);

        if (!l.alert.rule.empty())
        {
            o.set("rule", l.alert.rule);
        }

        if (!l.alert.evidence.empty())
        {
            o.set("evidence", l.alert.evidence);
        }

        if (!l.alert.ended.empty())
        {
            o.set("ended", l.alert.ended);
        }

        (l.alert.ended.empty() ? fresh : over).push(std::move(o));
    }

    return Json()
        .set("type", "alerts")
        .set("sent", Time::toIso(now))
        .set("new", std::move(fresh))
        .set("over", std::move(over))
        .set("open", std::int64_t(m_open))
        .dump();
}

Message AlertMessage::trial(const updraft::fleet::AlertSettings& s, TimePoint now)
{
    Message m = to(s, now);
    m.subject = "Updraft: Test";
    m.text = "This is how the fleet server's alerts arrive.\n";
    return m;
}

std::string AlertMessage::trialBody(TimePoint now)
{
    return Json().set("type", "test").set("sent", Time::toIso(now)).dump();
}
