#pragma once
// A stand-in OpenID Connect provider on loopback, with keys made for the run: discovery, a key set, an authorize page that
// signs its one person in at once, and a token endpoint that checks PKCE, the client and that a code works once. The suites
// bend one thing at a time.
#include "Test.h"
#include "updraft/base/Crypto.h"
#include "updraft/base/Json.h"
#include "updraft/base/TextCodec.h"
#include "updraft/base/Url.h"
#include "updraft/httpserver/HttpServer.h"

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

namespace updraft::test
{

// A throwaway signing key.
class ApprovalKey
{
public:
    enum class Kind
    {
        Rsa,
        Ec
    };

    explicit ApprovalKey(Kind kind, std::string id, int bits = 2048)
        : m_kind(kind),
          m_id(std::move(id)),
          m_key(kind == Kind::Rsa ? EVP_PKEY_Q_keygen(nullptr, nullptr, "RSA", std::size_t(bits))
                                  : EVP_PKEY_Q_keygen(nullptr, nullptr, "EC", "P-256"),
                EVP_PKEY_free)
    {}

    std::string sign(const std::string& text) const
    {
        std::unique_ptr<EVP_MD_CTX, decltype(&EVP_MD_CTX_free)> ctx(EVP_MD_CTX_new(), EVP_MD_CTX_free);
        std::size_t n = 0;
        const auto* in = reinterpret_cast<const unsigned char*>(text.data());
        EVP_DigestSignInit(ctx.get(), nullptr, EVP_sha256(), nullptr, m_key.get());
        EVP_DigestSign(ctx.get(), nullptr, &n, in, text.size());
        std::string out(n, '\0');
        EVP_DigestSign(ctx.get(), reinterpret_cast<unsigned char*>(out.data()), &n, in, text.size());
        out.resize(n);
        return m_kind == Kind::Rsa ? out : raw(out);
    }

    base::Json jwk() const
    {
        base::Json k;
        k.set("kid", m_id).set("use", "sig");

        if (m_kind == Kind::Rsa)
        {
            return k.set("kty", "RSA")
                .set("n", number(OSSL_PKEY_PARAM_RSA_N, 0))
                .set("e", number(OSSL_PKEY_PARAM_RSA_E, 0));
        }

        return k.set("kty", "EC")
            .set("crv", "P-256")
            .set("x", number(OSSL_PKEY_PARAM_EC_PUB_X, 32))
            .set("y", number(OSSL_PKEY_PARAM_EC_PUB_Y, 32));
    }

    std::string modulus() const { return *base::Base64Url::decode(jwk()["n"].asString(), 1024); }

    const std::string& id() const { return m_id; }

    std::string algorithm() const { return m_kind == Kind::Rsa ? "RS256" : "ES256"; }

private:
    std::string number(const char* name, int size) const
    {
        BIGNUM* b = nullptr;
        EVP_PKEY_get_bn_param(m_key.get(), name, &b);
        std::string out(std::size_t(size ? size : BN_num_bytes(b)), '\0');
        BN_bn2binpad(b, reinterpret_cast<unsigned char*>(out.data()), int(out.size()));
        BN_free(b);
        return base::Base64Url::encode(out);
    }

    static std::string raw(const std::string& der)
    {
        const auto* p = reinterpret_cast<const unsigned char*>(der.data());
        std::unique_ptr<ECDSA_SIG, decltype(&ECDSA_SIG_free)> s(d2i_ECDSA_SIG(nullptr, &p, long(der.size())),
                                                                ECDSA_SIG_free);
        std::string out(64, '\0');
        BN_bn2binpad(ECDSA_SIG_get0_r(s.get()), reinterpret_cast<unsigned char*>(out.data()), 32);
        BN_bn2binpad(ECDSA_SIG_get0_s(s.get()), reinterpret_cast<unsigned char*>(out.data()) + 32, 32);
        return out;
    }

    Kind m_kind;
    std::string m_id;
    std::unique_ptr<EVP_PKEY, decltype(&EVP_PKEY_free)> m_key;
};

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
    bool idTokenOnRefresh = true, rotate = false, giveRefresh = true;
    bool keepRefresh = false; // a second sign-in leaves the first one's refresh token good
    std::string clientId = "updraft", clientSecret;
    std::function<void(Json& claims)> bendClaims;
    std::function<std::string(const Json& claims)> mint; // instead of token()
    std::function<void(Json& discovery)> bendDiscovery;
    std::map<std::string, std::string> raw; // path -> a body to answer with instead
    std::atomic<int> delayMs{ 0 };
    std::atomic<int> keyFetches{ 0 }, discoveryFetches{ 0 }, tokenCalls{ 0 }, revoked{ 0 };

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

        std::lock_guard g(lock);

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
        Json d;
        const auto list = [](std::initializer_list<const char*> v)
        {
            Json a = Json::Array{};

            for (const char* x : v)
            {
                a.push(x);
            }

            return a;
        };

        d.set("issuer", issuer())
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
            bendDiscovery(d);
        }

        json(s, 200, d);
    }

    void authorize(const http::ResponderPtr& s, const http::Request& r)
    {
        const auto q = [&](const char* n)
        {
            return r.query.value(n);
        };

        lastAuthorize = Json()
                            .set("scope", q("scope"))
                            .set("claims", q("claims"))
                            .set("nonce", q("nonce"))
                            .set("method", q("code_challenge_method"));

        if (q("client_id") != clientId || q("response_type") != "code")
        {
            return s->send(400, "bad request");
        }

        const std::string code = base::Crypto::toHex(base::Crypto::randomBytes(16));
        m_codes[code] = { q("code_challenge"), q("redirect_uri"), q("nonce"), person };
        s->send(
            302, "",
            { { "Location", q("redirect_uri") + "?code=" + code + "&state=" + base::Url::percentEncode(q("state")) } });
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
        std::string challenge, redirect, nonce;
        Json person;
    };

    bool redeem(const http::Query& f, std::string* nonce, Json* who)
    {
        const auto it = m_codes.find(f.value("code"));

        if (it == m_codes.end())
        {
            return false;
        }

        const Code c = it->second;
        m_codes.erase(it);
        *nonce = c.nonce;
        *who = c.person;
        return f.value("redirect_uri") == c.redirect &&
               base::Base64Url::encode(base::Crypto::sha256(f.value("code_verifier"))) == c.challenge;
    }

    std::function<std::int64_t()> m_now;
    std::map<std::string, Code> m_codes;
    std::string m_refresh;
    int m_count = 0;
    http::HttpServer m_server; // last: its thread uses the rest
};

} // namespace updraft::test
