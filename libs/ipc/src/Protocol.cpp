#include "updraft/ipc/Protocol.h"

namespace updraft::ipc
{

using base::Json;

Reply Reply::ok(Json r)
{
    Reply x;
    x.result = std::move(r);
    return x;
}

Reply Reply::fail(std::string e)
{
    Reply x;
    x.error = e.empty() ? "failed" : std::move(e); // an empty error would read as success
    return x;
}

bool LineSplitter::feed(std::string_view bytes, std::vector<std::string>* lines)
{
    m_buf.append(bytes);
    std::size_t start = 0, nl;

    while ((nl = m_buf.find('\n', start)) != std::string::npos)
    {
        if (nl - start > kMaxLine)
        {
            return false;
        }

        lines->push_back(m_buf.substr(start, nl - start));
        start = nl + 1;
    }

    m_buf.erase(0, start);
    return m_buf.size() <= kMaxLine;
}

std::string Protocol::request(std::int64_t id, std::string_view method, const Json& params)
{
    Json o;
    o.set("id", id).set("method", method).set("params", params.isObject() ? params : Json(Json::Object()));
    return o.dump() + "\n";
}

std::string Protocol::response(const std::optional<Json>& id, const Reply& reply)
{
    Json o = Json::Object();

    if (id)
    {
        o.set("id", *id);
    }

    if (reply.failed())
    {
        o.set("error", reply.error);
    }
    else
    {
        o.set("result", reply.result.isObject() ? reply.result : Json(Json::Object()));
    }

    return o.dump() + "\n";
}

std::string Protocol::event(std::string_view name, const Json& params)
{
    Json o;
    o.set("event", name).set("params", params.isObject() ? params : Json(Json::Object()));
    return o.dump() + "\n";
}

std::string Protocol::malformed()
{
    return Json(Json::Object()).set("error", "malformed request").dump() + "\n";
}

// An object with a string "method"; params, when given, an object.
std::optional<Request> Protocol::parseRequest(std::string_view line)
{
    const auto doc = Json::parse(line);

    if (!doc || !doc->isObject() || !(*doc)["method"].isString())
    {
        return std::nullopt;
    }

    const Json& params = (*doc)["params"];

    if (!params.isNull() && !params.isObject())
    {
        return std::nullopt;
    }

    Request r;

    if (doc->contains("id"))
    {
        r.id = (*doc)["id"];
    }

    r.method = (*doc)["method"].asString();

    if (params.isObject())
    {
        r.params = params;
    }

    return r;
}

Incoming Protocol::parseIncoming(std::string_view line)
{
    Incoming in;
    const auto doc = Json::parse(line);

    if (!doc || !doc->isObject())
    {
        return in;
    }

    const Json& o = *doc;

    if (o["event"].isString())
    {
        in.kind = Incoming::Kind::Event;
        in.event = o["event"].asString();

        if (o["params"].isObject())
        {
            in.params = o["params"];
        }

        return in;
    }

    const auto id = o["id"].integer();

    if (!id)
    {
        return in;
    }

    in.kind = Incoming::Kind::Response;
    in.id = *id;

    if (o.contains("error"))
    {
        in.reply = Reply::fail(o["error"].isString() ? o["error"].asString() : "malformed error reply");
    }
    else
    {
        in.reply = Reply::ok(o["result"].isObject() ? o["result"] : Json(Json::Object()));
    }

    return in;
}

} // namespace updraft::ipc
