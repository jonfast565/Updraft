// +--------------------------------------------------------------------------------------------------+
// | File:        FakeProvider.h                                                                      |
// | Description: A stand-in sign-in provider on loopback whose person and token behaviour the tests  |
// |              can change.                                                                         |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-28                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "ApprovalKey.h"
#include "updraft/base/Base64Url.h"
#include "updraft/base/Crypto.h"
#include "updraft/base/Json.h"
#include "updraft/base/Url.h"
#include "updraft/httpserver/HttpServer.h"
#include "updraft/httpserver/Query.h"
#include "updraft/httpserver/Request.h"

#include <doctest/doctest.h>
#include <cmath>
#include <openssl/bn.h>
#include <openssl/core_names.h>
#include <openssl/ecdsa.h>
#include <openssl/evp.h>
#include <openssl/hmac.h>
#include <atomic>
#include <chrono>
#include <functional>
#include <map>
#include <memory>
#include <mutex>
#include <string>
#include <thread>

// A stand-in OpenID Connect provider on loopback, with keys made for the run: discovery, a key set, an authorize page
// that signs its one person in at once, and a token endpoint that checks PKCE, the client and that a code works once.
// The suites bend one thing at a time.

namespace updraft::test
{

class FakeProvider
{
public:
    using Json = base::Json;

    explicit FakeProvider(std::function<std::int64_t()> now)
        : m_now(std::move(now)),
          m_server(httpOptions(),
                   [this](const http::ResponderPtr& s, const http::Request& r)
                   {
                       serve(s, r);
                   })
    {
        std::string why;

        REQUIRE_MESSAGE(m_server.start(&why), why.c_str());
        person = *Json::parse(
            R"({"sub":"person-1","name":"Pat Person","email":"pat@example.com","email_verified":true,"groups":["staff"],"amr":["pwd","mfa"]})");
    }

    std::string issuer() const { return "http://127.0.0.1:" + std::to_string(m_server.port()); }

    std::uint16_t port() const { return m_server.port(); }

    // What the suites bend; set between requests.
    std::mutex lock;
    Json person;
    bool disabled = false; // the person is, at the provider: grants are refused
    bool idTokenOnRefresh = true;
    bool rotate = false;
    bool giveRefresh = true;
    bool keepRefresh = false; // a second sign-in leaves the first one's refresh token good
    std::string clientId = "updraft";
    std::string clientSecret;
    std::function<void(Json& claims)> bendClaims;
    std::function<std::string(const Json& claims)> mint; // instead of token()
    std::function<void(Json& discovery)> bendDiscovery;
    std::map<std::string, std::string> raw; // path -> a body to answer with instead
    std::atomic<int> delayMs{ 0 };
    std::atomic<int> keyFetches{ 0 };
    std::atomic<int> discoveryFetches{ 0 };
    std::atomic<int> tokenCalls{ 0 };
    std::atomic<int> revoked{ 0 };

    std::shared_ptr<ApprovalKey> key = std::make_shared<ApprovalKey>(ApprovalKey::Kind::Rsa, "k1");
    std::shared_ptr<ApprovalKey> published = key; // what the key set shows
    Json lastAuthorize;

    std::string token(const Json& claims) const
    {
        return token(claims, *key, Json().set("alg", key->algorithm()).set("kid", key->id()).set("typ", "JWT"));
    }

    static std::string token(const Json& claims, const ApprovalKey& k, const Json& header)
    {
        const std::string head = base::Base64Url::encode(header.dump()) + "." + base::Base64Url::encode(claims.dump());

        return head + "." + base::Base64Url::encode(k.sign(head));
    }

    static std::string hmacToken(const Json& claims, const std::string& secret, const Json& header)
    {
        const std::string head = base::Base64Url::encode(header.dump()) + "." + base::Base64Url::encode(claims.dump());
        unsigned char mac[32];
        unsigned n = 0;

        HMAC(EVP_sha256(), secret.data(), int(secret.size()), reinterpret_cast<const unsigned char*>(head.data()),
             head.size(), mac, &n);
        return head + "." + base::Base64Url::encode(std::string(reinterpret_cast<char*>(mac), n));
    }

private:
    static http::HttpServer::Options httpOptions() { return {}; }

    static void json(const http::ResponderPtr& s, int status, const Json& j) { s->sendJson(status, j); }

    void serve(const http::ResponderPtr& s, const http::Request& r)
    {
        if (const int ms = delayMs)
        {
            std::this_thread::sleep_for(std::chrono::milliseconds(ms));
        }

        std::lock_guard guard(lock);

        if (const auto it = raw.find(r.path); it != raw.end())
        {
            return s->send(200, it->second, { { "Content-Type", "application/json" } });
        }

        if (r.path == "/.well-known/openid-configuration")
        {
            return discovery(s);
        }

        if (r.path == "/keys")
        {
            ++keyFetches;

            Json keys = Json::Array{};

            keys.push(published->jwk());
            return json(s, 200, Json().set("keys", std::move(keys)));
        }

        if (r.path == "/authorize")
        {
            return authorize(s, r);
        }

        if (r.path == "/token")
        {
            return tokens(s, http::Query::parse(r.body), r);
        }

        if (r.path == "/revoke")
        {
            ++revoked;
        }

        s->send(r.path == "/revoke" ? 200 : 404, "");
    }

    void discovery(const http::ResponderPtr& s)
    {
        ++discoveryFetches;

        Json currentJson;

        const auto list = [](std::initializer_list<const char*> v)
        {
            Json array = Json::Array{};

            for (const char* x : v)
            {
                array.push(x);
            }

            return array;
        };

        currentJson.set("issuer", issuer())
            .set("authorization_endpoint", issuer() + "/authorize")
            .set("token_endpoint", issuer() + "/token")
            .set("jwks_uri", issuer() + "/keys")
            .set("end_session_endpoint", issuer() + "/logout")
            .set("revocation_endpoint", issuer() + "/revoke")
            .set("response_types_supported", list({ "code" }))
            .set("code_challenge_methods_supported", list({ "S256" }))
            .set("scopes_supported", list({ "openid", "offline_access" }));

        if (bendDiscovery)
        {
            bendDiscovery(currentJson);
        }

        json(s, 200, currentJson);
    }

    void authorize(const http::ResponderPtr& s, const http::Request& r)
    {
        const auto one = [&](const char* n)
        {
            return r.query.value(n);
        };

        lastAuthorize = Json()
                            .set("scope", one("scope"))
                            .set("claims", one("claims"))
                            .set("nonce", one("nonce"))
                            .set("method", one("code_challenge_method"));

        if (one("client_id") != clientId || one("response_type") != "code")
        {
            return s->send(400, "bad request");
        }

        const std::string code = base::Crypto::toHex(base::Crypto::randomBytes(16));

        m_codes[code] = { one("code_challenge"), one("redirect_uri"), one("nonce"), person };
        s->send(302, "",
                {
                    {
                        "Location",
                        one("redirect_uri") + "?code=" + code + "&state=" + base::Url::percentEncode(one("state"))
                    }
                });
    }

    bool clientOk(const http::Query& f, const http::Request& r) const
    {
        const std::string basic = "Basic " + base::Crypto::toBase64(clientId + ":" + clientSecret);

        return clientSecret.empty() ? f.value("client_id") == clientId && r.header("authorization").empty()
                                    : r.header("authorization") == basic;
    }

    void tokens(const http::ResponderPtr& s, const http::Query& f, const http::Request& r)
    {
        ++tokenCalls;

        if (!clientOk(f, r))
        {
            return json(s, 401, Json().set("error", "invalid_client"));
        }

        const bool refresh = f.value("grant_type") == "refresh_token";
        std::string nonce;
        Json claims = person;

        if (refresh ? f.value("refresh_token") != m_refresh || m_refresh.empty() : !redeem(f, &nonce, &claims))
        {
            return json(s, 400, Json().set("error", "invalid_grant"));
        }

        if (disabled)
        {
            return json(
                s, 400,
                Json().set("error", "invalid_grant").set("error_description", "the account is disabled <script>"));
        }

        claims.set("iss", issuer()).set("aud", clientId).set("iat", m_now()).set("exp", m_now() + 300);

        if (!refresh)
        {
            claims.set("nonce", nonce);
        }

        if (bendClaims)
        {
            bendClaims(claims);
        }

        Json out;

        out.set("access_token", "unused").set("token_type", "Bearer");

        if (!refresh || idTokenOnRefresh)
        {
            out.set("id_token", mint ? mint(claims) : token(claims));
        }

        if ((!refresh && !(keepRefresh && !m_refresh.empty())) || rotate)
        {
            m_refresh = "refresh-" + std::to_string(++m_count);
        }

        if (giveRefresh && (!refresh || rotate))
        {
            out.set("refresh_token", m_refresh);
        }

        json(s, 200, out);
    }

    struct Code
    {
        std::string challenge;
        std::string redirect;
        std::string nonce;
        Json person;
    };

    bool redeem(const http::Query& f, std::string* nonce, Json* who)
    {
        const auto it = m_codes.find(f.value("code"));

        if (it == m_codes.end())
        {
            return false;
        }

        const Code code = it->second;

        m_codes.erase(it);

        *nonce = code.nonce;
        *who = code.person;

        return f.value("redirect_uri") == code.redirect &&
               base::Base64Url::encode(base::Crypto::sha256(f.value("code_verifier"))) == code.challenge;
    }

    std::function<std::int64_t()> m_now;
    std::map<std::string, Code> m_codes;
    std::string m_refresh;
    int m_count = 0;
    http::HttpServer m_server; // last: its thread uses the rest
};

} // namespace updraft::test
