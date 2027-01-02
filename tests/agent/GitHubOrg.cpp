#include "GitHubOrg.h"

#include "support/Test.h"
#include "updraft/base/Base64Url.h"
#include "updraft/base/Text.h"

#include <openssl/evp.h>
#include <openssl/pem.h>
#include <openssl/rsa.h>

#include <algorithm>
#include <memory>

using base::Base64Url;
using base::Json;
using base::Text;
using Answer = GitHubRunners::Answer;

namespace
{

Answer said(int status, const std::string& message)
{
    return { status, Json().set("message", message).dump(), {} };
}

} // namespace

int GitHubOrg::pageOf(const std::string& path)
{
    const std::size_t at = path.find("&page=");

    return at == std::string::npos ? 1 : std::stoi(path.substr(at + 6));
}

std::string GitHubOrg::newKey(int bits)
{
    const std::unique_ptr<EVP_PKEY, decltype(&EVP_PKEY_free)> key(EVP_RSA_gen(unsigned(bits)), &EVP_PKEY_free);
    const std::unique_ptr<BIO, decltype(&BIO_free_all)> out(BIO_new(BIO_s_mem()), &BIO_free_all);

    REQUIRE(PEM_write_bio_PrivateKey_traditional(out.get(), key.get(), nullptr, nullptr, 0, nullptr, nullptr) == 1);

    char* data = nullptr;
    const long size = BIO_get_mem_data(out.get(), &data);

    return { data, std::size_t(size) };
}

GitHubRunners GitHubOrg::client()
{
    const auto send = [this](const std::string& m, const std::string& p, const std::string& t, const std::string& b)
    {
        return run(m, p, t, b);
    };

    return
    {
        GitHubApp("Iv23abc", key),
        send,
        [this]
        {
        return clock;
        }
    };
}

int GitHubOrg::asked(const std::string& start) const
{
    const auto matches = [&](const std::string& c)
    {
        return c.starts_with(start);
    };

    return int(std::ranges::count_if(calls, matches));
}

bool GitHubOrg::isApp(const std::string& bearer) const
{
    const auto parts = Text::split(bearer, '.');

    if (parts.size() != 3)
    {
        return false;
    }

    const std::unique_ptr<BIO, decltype(&BIO_free_all)> in(BIO_new_mem_buf(key.data(), int(key.size())), &BIO_free_all);
    const std::unique_ptr<EVP_PKEY, decltype(&EVP_PKEY_free)> mine(
        PEM_read_bio_PrivateKey(in.get(), nullptr, nullptr, nullptr), &EVP_PKEY_free);
    const std::unique_ptr<EVP_MD_CTX, decltype(&EVP_MD_CTX_free)> context(EVP_MD_CTX_new(), &EVP_MD_CTX_free);
    const std::string signature = Base64Url::decode(parts[2], 1024).value_or("");
    const std::string text = parts[0] + "." + parts[1];

    REQUIRE(EVP_DigestVerifyInit(context.get(), nullptr, EVP_sha256(), nullptr, mine.get()) == 1);

    if (EVP_DigestVerify(context.get(), reinterpret_cast<const unsigned char*>(signature.data()), signature.size(),
                         reinterpret_cast<const unsigned char*>(text.data()), text.size()) != 1)
    {
        return false;
    }

    const auto head = Json::parse(Base64Url::decode(parts[0], 1024).value_or(""));
    const auto claims = Json::parse(Base64Url::decode(parts[1], 1024).value_or(""));
    const std::int64_t now = std::chrono::duration_cast<std::chrono::seconds>(clock.time_since_epoch()).count();
    const std::int64_t until = (*claims)["exp"].asInt();

    return (*head)["alg"].asString() == "RS256" && (*claims)["iss"].asString() == "Iv23abc" &&
           (*claims)["iat"].asInt() <= now && until > now && until <= now + 600;
}

Json GitHubOrg::told(std::int64_t id, const Runner& r)
{
    return Json()
        .set("id", double(id))
        .set("name", r.name)
        .set("os", "Linux")
        .set("status", "online")
        .set("busy", r.busy)
        .set("version", r.version);
}

Answer GitHubOrg::list(const std::string& path) const
{
    const std::size_t at = path.find("&name=");
    Json list = Json::Array{};
    int n = 0;

    const auto put = [&](std::int64_t id, const Runner& r)
    {
        const bool fits =
            at == std::string::npos || Text::contains(r.name, path.substr(at + 6)); // a part of it will do
        if (fits && n++ / 100 == pageOf(path) - 1)
        {
            list.push(told(id, r));
        }
    };

    for (int i = 0; i < others; ++i)
    {
        put(100000 + i, { "other-" + std::to_string(i), i % 2 == 0 });
    }

    for (const auto& [id, r] : runners)
    {
        put(id, r);
    }

    return { 200, Json().set("total_count", double(n)).set("runners", std::move(list)).dump(), {} };
}

Answer GitHubOrg::groups(const std::string& path) const
{
    Json list = Json::Array{};

    for (int i = (pageOf(path) - 1) * 100; i < std::min(others + 1, pageOf(path) * 100); ++i)
    {
        const bool ours = i == others;

        list.push(Json()
                      .set("id", double(ours ? 7 : 1000 + i))
                      .set("name", ours ? "basement" : "g" + std::to_string(i))
                      .set("allows_public_repositories", ours && isPublic));
    }

    return { 200, Json().set("runner_groups", std::move(list)).dump(), {} };
}

Answer GitHubOrg::add(const std::string& body)
{
    const auto json = Json::parse(body);

    REQUIRE((json && (*json)["runner_group_id"].asInt() == 7 && (*json)["labels"].array().size() == 1));

    const std::int64_t id = 21 + std::int64_t(runners.size());

    runners[id] = { (*json)["name"].asString() };

    if (loses)
    {
        return { 0, {}, "broke off" };
    }

    return { 201, Json().set("runner", told(id, runners[id])).set("encoded_jit_config", "c2VjcmV0").dump(), {} };
}

Answer GitHubOrg::run(const std::string& method, const std::string& path, const std::string& bearer,
                      const std::string& body)
{
    calls.push_back(method + " " + path);
    lastBody = body;

    if (noAnswer || away)
    {
        return noAnswer ? Answer{ 0, {}, "no connection" } : said(away, "Server Error");
    }

    if (path == "/orgs/my-org/installation" || path == "/app/installations/5/access_tokens")
    {
        if (!isApp(bearer))
        {
            return said(401, "A JSON web token could not be decoded");
        }

        if (method == "GET")
        {
            return { 200, R"({"id":5})", {} };
        }

        REQUIRE(body == R"({"permissions":{"organization_self_hosted_runners":"write"}})"); // nothing more

        const std::string token = "ghs_" + std::to_string(calls.size());

        tokens.insert(token);

        return
        {
            201,
            Json().set("token", token).set("expires_at", base::Time::toIso(clock + std::chrono::hours(1))).dump(),
            {}
        };
    }

    lastBearer = bearer;

    if (!tokens.contains(bearer))
    {
        return said(401, "Bad credentials");
    }

    if (noRight || !path.starts_with("/orgs/my-org/actions/"))
    {
        return said(404, "Not Found");
    }

    const std::string rest = path.substr(21);

    if (method == "GET" && rest.starts_with("runner-groups?"))
    {
        return groups(path);
    }

    if (method == "GET" && rest.starts_with("runners?"))
    {
        return list(path);
    }

    if (method == "GET" && rest == "runners/deprecations/2.330.0")
    {
        return { 200, R"({"runner_version":"2.330.0","runtime_deprecates_at":"2027-02-20T00:00:00Z"})", {} };
    }

    if (method == "POST" && rest == "runners/generate-jitconfig")
    {
        return add(body);
    }

    REQUIRE((method == "DELETE" && rest.starts_with("runners/")));

    const std::int64_t id = std::stoll(rest.substr(8));

    if (!runners.contains(id))
    {
        return said(404, "Not Found");
    }

    if (runners[id].busy)
    {
        return said(422, "Runner is currently running a job and cannot be deleted");
    }

    runners.erase(id);

    return { 204, {}, {} };
}
