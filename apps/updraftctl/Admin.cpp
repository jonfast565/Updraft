#include "Admin.h"

#include "HttpSync.h"
#include "updraft/base/SecretPrompt.h"
#include "updraft/base/Text.h"
#include "updraft/base/Url.h"
#include "updraft/fleet_client/ServerText.h"

#include <cstdio>
#include <cstdlib>
#include <iostream>
#include <map>

std::string Admin::baseOf(const std::string& server)
{
    std::string base = server.substr(0, server.find_first_of("?#"));

    while (!base.empty() && base.back() == '/')
    {
        base.pop_back();
    }

    return base;
}

std::string Admin::queryText(const std::map<std::string, std::string>& query)
{
    std::string text;

    for (const auto& [name, value] : query)
    {
        text += (text.empty() ? "?" : "&") + updraft::base::Url::percentEncode(name) + "=" +
                updraft::base::Url::percentEncode(value);
    }

    return text;
}

updraft::base::Json Admin::parsed(const std::string& text, bool raw)
{
    updraft::base::Json json = updraft::base::Json::parse(text).value_or(updraft::base::Json());

    return raw ? json : updraft::fleet_client::ServerText::clean(json); // it goes to a terminal
}

updraft::io::HttpRequest Admin::request(const std::string& method, const std::string& url,
                                        const std::string& body) const
{
    updraft::io::HttpRequest req;
    req.method = method;
    req.url = url;
    req.body = body;

    req.setHeader("Authorization", "Bearer " + m_token); // redirects are not followed: the token stays here

    if (!body.empty())
    {
        req.setHeader("Content-Type", "application/json");
    }

    req.timeoutMs = 30000;
    return req;
}

std::string Admin::errorOf(const HttpSync::Reply& reply, const updraft::base::Json& json)
{
    if (reply.status == 401)
    {
        return "the fleet server refused the token (--token-file), or your sign-in has ended (updraftctl fleet login)";
    }

    const std::string text =
        reply.status && reply.error.empty()
            ? updraft::base::Text::trimmed("fleet server: HTTP " + std::to_string(reply.status) + " " +
                                           updraft::fleet_client::ServerText::line(json["message"].asString()))
            : reply.error;
    const bool wantsCode = reply.status == 403 && json["confirm"].asBool();

    return wantsCode ? text + " Run it in a terminal, or sign in again first (updraftctl fleet login)." : text;
}

std::optional<updraft::base::Json> Admin::call(const std::string& method, const std::string& path,
                                               const std::string& body, std::string* error,
                                               const std::map<std::string, std::string>& query, bool raw) const
{
    const auto url = updraft::base::Url::parse(m_server);
    if (!url || (url->scheme() != "https" && url->scheme() != "http"))
    {
        *error = "--server must be an http(s) URL";

        return std::nullopt;
    }

    const std::string base = baseOf(m_server);
    const updraft::io::HttpRequest req = request(method, base + path + queryText(query), body);
    HttpSync::Reply reply = HttpSync::run(req);
    updraft::base::Json json = parsed(reply.body, raw);

    if (reply.status == 401 && json["renew"].asBool() && renew(base))
    {
        // refused before anything was done, so asking again repeats nothing
        reply = HttpSync::run(req);
        json = parsed(reply.body, raw);
    }

    if (reply.status == 403 && json["confirm"].asBool() && confirm(base))
    {
        // the server signs only for somebody who showed a code lately
        reply = HttpSync::run(req);
        json = parsed(reply.body, raw);
    }

    answered = reply.status != 0 && reply.error.empty();

    if (reply.status != 200 || !reply.error.empty())
    {
        *error = errorOf(reply, json);

        return std::nullopt;
    }

    return json;
}

bool Admin::confirm(const std::string& base) const
{
    using updraft::base::SecretPrompt;

    for (int tries = 0; tries < 3 && SecretPrompt::interactive(); ++tries)
    {
        std::string why;
        const auto code = SecretPrompt::read("Code from your authenticator app, or a recovery code", &why);

        if (!code || code->empty())
        {
            return false;
        }

        updraft::io::HttpRequest req;
        req.method = "POST";
        req.url = base + "/admin/session/confirm";
        req.body = updraft::base::Json().set("code", *code).dump();

        req.setHeader("Authorization", "Bearer " + m_token);
        req.setHeader("Content-Type", "application/json");
        req.timeoutMs = 30000;

        const HttpSync::Reply reply = HttpSync::run(std::move(req));

        if (reply.status == 200)
        {
            return true;
        }

        std::cerr << updraft::fleet_client::ServerText::line(
                         updraft::base::Json::parse(reply.body).value_or(updraft::base::Json())["message"].asString())
                  << "\n";

        if (reply.status != 400)
        {
            return false;
        }
    }

    return false;
}

bool Admin::renew(const std::string& base) const
{
    updraft::io::HttpRequest req;
    req.method = "POST";
    req.url = base + "/admin/session/renew";

    req.setHeader("Authorization", "Bearer " + m_token);
    req.timeoutMs = 30000;
    return HttpSync::run(std::move(req)).status == 200;
}
