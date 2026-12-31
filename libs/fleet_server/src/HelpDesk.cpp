#include "HelpDesk.h"

#include "updraft/base/Text.h"
#include "updraft/base/Time.h"
#include "updraft/fleet/AuditEntry.h"

using updraft::HelpRequest;
using updraft::HelpState;
using updraft::base::Json;
using updraft::base::Text;
using updraft::base::Time;
using updraft::http::HttpServer;

namespace
{

const std::string kPath = "/admin/help";
const updraft::http::Headers kFresh
{
    {
        "Cache-Control",
        "no-store"
    }
};

}

Json HelpDesk::no(const char* why)
{
    return Json().set("message", why).set("ok", false);
}

bool HelpDesk::handle(const ResponderPtr& s, const Request& r, const std::string& who)
{
    if (r.path.starts_with(kPath + '/'))
    {
        return change(s, r, who), true;
    }

    if (r.path != kPath)
    {
        return false;
    }

    Json all
    {
        Json::Array{}
    };

    for (const auto& i : m_store.list(r.query.value("closed") == "1"))
    {
        all.push(i.toJson());
    }

    s->sendJson(200, Json().set("requests", std::move(all)).set("kept_days", m_keptDays).set("ok", true), kFresh);
    return true;
}

void HelpDesk::change(const ResponderPtr& s, const Request& r, const std::string& who)
{
    const auto body = HttpServer::parseObject(r.body).value_or(Json());
    const auto to = HelpState::stateOf(body["state"].asString());
    std::int64_t number = 0;

    if (!Text::toInt64(r.path.substr(kPath.size() + 1), &number) || !to || *to == HelpState::State::Sent)
    {
        return s->sendJson(400, no("expected {\"state\":\"taken\" or \"closed\"}"), kFresh);
    }

    std::string machine;
    const auto now = Time::now();

    switch (m_store.move(number, *to, updraft::fleet::AuditEntry::clean(who, 128), Time::toIso(now), &machine))
    {
    case HelpStore::Moved::Unknown:
        return s->sendJson(404, no("there is no such request any more"), kFresh);
    case HelpStore::Moved::Already:
        return s->sendJson(409, no("it is so already"), kFresh);
    case HelpStore::Moved::Failed:
        return s->sendJson(500, no("the server could not store it"), kFresh);
    case HelpStore::Moved::Done:
        break;
    }

    m_audit.changed(std::string("help-") + HelpState::name(*to), machine, Json().set("request", number), now);
    m_changed();
    s->sendJson(200, Json().set("ok", true), kFresh);
}

std::vector<AlertDesk::Event> HelpDesk::events() const
{
    std::vector<AlertDesk::Event> out;

    for (const auto& i : m_store.waiting())
    {
        out.push_back(
            { "help:" + std::to_string(i.number), i.machine, i.received, HelpRequest::subjectText(i.request.subject) });
    }

    return out;
}
