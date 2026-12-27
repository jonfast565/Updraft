#include "updraft/agent/MessageKeeper.h"

#include "updraft/fleet/Command.h"

#include <algorithm>

namespace updraft::agent
{

using base::Json;
using base::Time;
using base::TimePoint;

MessageKeeper::MessageKeeper(io::Scheduler& scheduler, Host host)
    : m_host(std::move(host)),
      m_timer(scheduler)
{
    m_timer.setRepeating(true);
    m_timer.setCallback(
        [this]
        {
            look();
        });
}

std::string MessageKeeper::add(const std::string& id, const std::string& by, const fleet::UserMessage& message,
                               TimePoint expires)
{
    if (m_waiting.size() >= kMost)
    {
        return "too-many";
    }

    m_waiting.push_back({ id, by, message, m_host.now(), expires });
    m_timer.start(std::chrono::seconds(30));
    changed();
    return {};
}

bool MessageKeeper::shown(const std::string& id)
{
    if (std::erase_if(m_waiting,
                      [&](const Waiting& w)
                      {
                          return w.id == id;
                      }) == 0)
    {
        return false;
    }

    changed();
    m_host.result(id, "applied", "shown");
    return true;
}

void MessageKeeper::look()
{
    const TimePoint now = m_host.now();
    std::vector<std::string> late;

    for (const Waiting& w : m_waiting)
    {
        if (w.expires <= now)
        {
            late.push_back(w.id);
        }
    }

    std::erase_if(m_waiting,
                  [now](const Waiting& w)
                  {
                      return w.expires <= now;
                  });

    if (!late.empty())
    {
        changed();
    }

    for (const std::string& id : late)
    {
        m_host.result(id, "failed", "not-shown");
    }

    if (m_waiting.empty())
    {
        m_timer.stop();
    }
}

void MessageKeeper::resume(const std::string& state)
{
    m_waiting = parse(state);

    if (m_waiting.empty())
    {
        return;
    }

    m_timer.start(std::chrono::seconds(30));
    look();
}

void MessageKeeper::abandon(const std::string& state, const std::function<void(const std::string& id)>& each)
{
    for (const Waiting& w : parse(state))
    {
        each(w.id);
    }
}

Json MessageKeeper::view() const
{
    Json all = Json::Array{};

    for (const Waiting& w : m_waiting)
    {
        Json o = fleet::UserMessage::toJson(w.message);
        all.push(o.set("urgent", w.message.urgent).set("id", w.id).set("by", w.by).set("sent", Time::toIso(w.sent)));
    }

    return all;
}

void MessageKeeper::changed()
{
    Json all = Json::Array{};

    for (const Waiting& w : m_waiting)
    {
        all.push(Json()
                     .set("id", w.id)
                     .set("by", w.by)
                     .set("message", fleet::UserMessage::toJson(w.message))
                     .set("sent", Time::toIso(w.sent))
                     .set("expires", Time::toIso(w.expires)));
    }

    m_host.save(m_waiting.empty() ? std::string() : all.dump());
    m_host.changed();
}

// What can't be read is left out: a message is no reason for anything else to stop.
std::vector<MessageKeeper::Waiting> MessageKeeper::parse(const std::string& state)
{
    std::vector<Waiting> out;

    const auto all = Json::parse(state);
    for (const Json& o : all ? all->array() : Json::Array{})
    {
        const auto sent = Time::parseIso(o["sent"].asString()), expires = Time::parseIso(o["expires"].asString());

        Waiting w
        {
            o["id"].asString(),
            o["by"].asString(),
            {},
            sent.value_or(TimePoint{}),
            expires.value_or(TimePoint{})
        };

        std::string why;
        if (sent && expires && fleet::CommandCodec::validId(w.id) &&
            fleet::UserMessage::read(o["message"], &w.message, &why) && out.size() < kMost)
        {
            out.push_back(std::move(w));
        }
    }

    return out;
}

} // namespace updraft::agent
