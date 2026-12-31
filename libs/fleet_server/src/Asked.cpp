#include "Asked.h"

#include "updraft/accounts/AccountRules.h"
#include "updraft/base/Text.h"
#include "updraft/httpserver/HttpServer.h"

using updraft::accounts::AccountRules;
using updraft::base::Json;
using updraft::base::Text;
using updraft::http::HttpServer;

std::string Asked::bearer(const updraft::http::Request& r)
{
    const std::string header = r.header("authorization");

    return header.starts_with("Bearer ") ? header.substr(7) : std::string();
}

Json Asked::body(const updraft::http::Request& r)
{
    return HttpServer::parseObject(r.body).value_or(Json(Json::Object()));
}

std::string Asked::part(const Request& r, std::size_t segment)
{
    const auto parts = Text::split(r.path, '/');

    return segment < parts.size() ? parts[segment] : std::string();
}

std::string Asked::client(const Json& body)
{
    const std::string& client = body["client"].asString();

    return AccountRules::checkDisplayName(client).empty() ? client : std::string();
}
