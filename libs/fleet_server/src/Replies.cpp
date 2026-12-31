#include "Replies.h"

#include "updraft/base/Text.h"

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
