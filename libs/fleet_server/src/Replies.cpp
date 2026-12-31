#include "Replies.h"

#include "updraft/base/Text.h"
#include "updraft/base/Time.h"

#include <chrono>
#include <utility>

using updraft::base::Json;

Json Replies::message(bool ok, const std::string& text)
{
    Json json;

    json.set("message", text).set("ok", ok);
    return json;
}

bool Replies::send(const ResponderPtr& s, const OwnKey::Answer& answer)
{
    s->sendJson(answer.status, answer.body, { { "Cache-Control", "no-store" } });
    return true;
}

bool Replies::send(const ResponderPtr& s, const std::optional<OwnKey::Answer>& answer)
{
    return answer && send(s, *answer);
}

bool Replies::isGet(const ResponderPtr& s, const Request& r)
{
    if (r.method != "GET")
    {
        s->sendJson(405, message(false, "use GET"));
    }

    return r.method == "GET";
}

std::optional<std::int64_t> Replies::after(const ResponderPtr& s, const Request& r)
{
    const std::string text = r.query.value("after");
    std::int64_t number = 0;

    if (!text.empty() && !updraft::base::Text::toInt64(text, &number))
    {
        s->sendJson(400, message(false, "after must be a number"));
        return std::nullopt;
    }

    return number;
}

std::string Replies::iso(std::int64_t seconds)
{
    return seconds ? updraft::base::Time::toIso(updraft::base::TimePoint(std::chrono::seconds(seconds)))
                   : std::string();
}

void Replies::refuse(const ResponderPtr& s, int status, const std::string& message, Json extra)
{
    s->sendJson(status, extra.set("message", message).set("ok", false));
}

void Replies::done(const ResponderPtr& s, Json body)
{
    s->sendJson(200, body.set("ok", true), { { "Cache-Control", "no-store" } });
}

void Replies::settle(const ResponderPtr& s, const std::string& why, Json body)
{
    if (why.empty())
    {
        return done(s, std::move(body));
    }

    refuse(s, 409, why);
}
