#include "updraft/ipc/Protocol.h"

#include "updraft/ipc/Incoming.h"
#include "updraft/ipc/Reply.h"
#include "updraft/ipc/Request.h"

namespace updraft::ipc
{

using base::Json;

std::string Protocol::request(std::int64_t id, std::string_view method, const Json& params)
{
    Json json;

    json.set("id", id).set("method", method).set("params", params.isObject() ? params : Json(Json::Object()));
    return json.dump() + "\n";
}

std::string Protocol::response(const std::optional<Json>& id, const Reply& reply)
{
    Json object = Json::Object();

    if (id)
    {
        object.set("id", *id);
    }

    if (reply.failed())
    {
        object.set("error", reply.error);
    }
    else
    {
        object.set("result", reply.result.isObject() ? reply.result : Json(Json::Object()));
    }

    return object.dump() + "\n";
}

std::string Protocol::event(std::string_view name, const Json& params)
{
    Json json;

    json.set("event", name).set("params", params.isObject() ? params : Json(Json::Object()));
    return json.dump() + "\n";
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

    Request request;

    if (doc->contains("id"))
    {
        request.id = (*doc)["id"];
    }

    request.method = (*doc)["method"].asString();

    if (params.isObject())
    {
        request.params = params;
    }

    return request;
}

Incoming Protocol::parseIncoming(std::string_view line)
{
    Incoming in;
    const auto doc = Json::parse(line);

    if (!doc || !doc->isObject())
    {
        return in;
    }

    const Json& json = *doc;

    if (json["event"].isString())
    {
        in.kind = Incoming::Kind::Event;
        in.event = json["event"].asString();

        if (json["params"].isObject())
        {
            in.params = json["params"];
        }

        return in;
    }

    const auto id = json["id"].integer();

    if (!id)
    {
        return in;
    }

    in.kind = Incoming::Kind::Response;
    in.id = *id;

    if (json.contains("error"))
    {
        in.reply = Reply::fail(json["error"].isString() ? json["error"].asString() : "malformed error reply");
    }
    else
    {
        in.reply = Reply::ok(json["result"].isObject() ? json["result"] : Json(Json::Object()));
    }

    return in;
}

} // namespace updraft::ipc
