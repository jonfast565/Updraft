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

std::optional<updraft::base::Json> Admin::call(const std::string& method, const std::string& path,
                                               const std::string& body, std::string* error,
                                               const std::map<std::string, std::string>& query, bool raw) const
{
    const auto cleaned = [raw](const std::string& text)
    {
        updraft::base::Json j = updraft::base::Json::parse(text).value_or(updraft::base::Json());
        return raw ? j : updraft::fleet_client::ServerText::clean(j);
    }; // it goes to a terminal

    const auto u = updraft::base::Url::parse(m_server);
    if (!u || (u->scheme() != "https" && u->scheme() != "http"))
    {
        *error = "--server must be an http(s) URL";
        return std::nullopt;
    }

    std::string base = m_server.substr(0, m_server.find_first_of("?#"));

    while (!base.empty() && base.back() == '/')
    {
        base.pop_back();
    }

    std::string q;

    for (const auto& [k, v] : query)
    {
        q +=
            (q.empty() ? "?" : "&") + updraft::base::Url::percentEncode(k) + "=" + updraft::base::Url::percentEncode(v);
    }

    updraft::io::HttpRequest req;
    req.method = method;
    req.url = base + path + q;
    req.body = body;
    req.setHeader("Authorization", "Bearer " + m_token); // redirects are not followed: the token stays here

    if (!body.empty())
    {
        req.setHeader("Content-Type", "application/json");
    }

    req.timeoutMs = 30000;
    HttpSync::Reply r = HttpSync::run(req);
    updraft::base::Json o = cleaned(r.body);

    if (r.status == 401 && o["renew"].asBool() && renew(base))
    {
        // refused before anything was done, so asking again repeats nothing
        r = HttpSync::run(req);
        o = cleaned(r.body);
    }

    if (r.status == 403 && o["confirm"].asBool() && confirm(base))
    {
        // the server signs only for somebody who showed a code lately
        r = HttpSync::run(req);
        o = cleaned(r.body);
    }

    answered = r.status != 0 && r.error.empty();

    if (r.status == 401)
    {
        *error =
            "the fleet server refused the token (--token-file), or your sign-in has ended (updraftctl fleet login)";
        return std::nullopt;
    }

    if (r.status != 200 || !r.error.empty())
    {
        *error = r.status && r.error.empty()
                     ? updraft::base::Text::trimmed("fleet server: HTTP " + std::to_string(r.status) + " " +
                                                    updraft::fleet_client::ServerText::line(o["message"].asString()))
                     : r.error;
        if (r.status == 403 && o["confirm"].asBool())
        {
            *error += " Run it in a terminal, or sign in again first (updraftctl fleet login).";
        }

        return std::nullopt;
    }

    return o;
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
        const HttpSync::Reply r = HttpSync::run(std::move(req));

        if (r.status == 200)
        {
            return true;
        }

        std::cerr << updraft::fleet_client::ServerText::line(
                         updraft::base::Json::parse(r.body).value_or(updraft::base::Json())["message"].asString())
                  << "\n";

        if (r.status != 400)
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
