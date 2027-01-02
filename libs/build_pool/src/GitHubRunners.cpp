#include "updraft/build_pool/GitHubRunners.h"

#include "updraft/base/Text.h"
#include "updraft/base/Url.h"
#include "updraft/build_pool/BuildVm.h"
#include "updraft/io/SystemProxy.h"
#include "updraft/io_curl/OneRequest.h"

#include <algorithm>

namespace updraft::build_pool
{

using base::Json;
using base::Text;
using base::Url;
using namespace std::chrono_literals;

namespace
{

constexpr std::size_t kLongestAnswer = 4 * 1024 * 1024;
constexpr std::size_t kLongestSecret = 48 * 1024;
constexpr auto kLookLasts = 10s;
constexpr auto kTokenSpare = 5min;

} // namespace

// What GitHub says went wrong, in one line.
std::string GitHubRunners::saidBy(const Json& json)
{
    std::string said = json["message"].asString();

    const auto matches = [](char c)
    {
        return static_cast<unsigned char>(c) < 0x20;
    };

    std::ranges::replace_if(said, matches, ' ');

    return Text::leftUtf16(Text::trimmed(said), 200);
}

bool GitHubRunners::isSecret(const std::string& text)
{
    const auto good = [](char c)
    {
        return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '+' || c == '/' ||
               c == '=' || c == '-' || c == '_';
    };

    return !text.empty() && text.size() <= kLongestSecret && std::ranges::all_of(text, good);
}

bool GitHubRunners::isVersion(const std::string& text)
{
    return !text.empty() && text.size() <= 32 && text.find_first_not_of("0123456789.") == std::string::npos;
}

GitHubRunners::Send GitHubRunners::overHttps()
{
    return [](const std::string& method, const std::string& path, const std::string& bearer, const std::string& body)
    {
        io::HttpRequest request;
        request.method = method;
        request.url = "https://api.github.com" + path;
        request.body = body;
        request.timeoutMs = 30 * 1000;

        request.setHeader("Authorization", "Bearer " + bearer);
        request.setHeader("Accept", "application/vnd.github+json");
        request.setHeader("X-GitHub-Api-Version", "2022-11-28");
        request.setHeader("User-Agent", "updraftd");

        if (!body.empty())
        {
            request.setHeader("Content-Type", "application/json");
        }

        io::OneRequest once;

        once.client().setProxyResolver(&io::SystemProxy::forUrl);

        io::OneRequest::Answer a = once.run(std::move(request), kLongestAnswer);
        return Answer
        {
            a.status,
            std::move(a.body),
            a.status     ? ""
            : a.insecure ? "GitHub's certificate is not trusted here"
            : a.timedOut ? "GitHub did not answer in time"
                         : "no connection to GitHub, or it broke off"
        };
    };
}

// No text of an answer but GitHub's own message gets any further: others may have a token in them.
GitHubRunners::Reply GitHubRunners::ask(const std::string& method, const std::string& path, const std::string& bearer,
                                        const std::string& body) const
{
    const Answer a = m_send(method, path, bearer, body);
    Reply out;
    out.status = a.status;

    if (auto json = Json::parse(a.body); json && json->isObject())
    {
        out.json = std::move(*json);
    }

    if (out.ok())
    {
        return out;
    }

    const std::string said = saidBy(out.json);
    const bool tooMuch = (a.status == 403 || a.status == 429) && Text::contains(Text::lower(said), "rate limit");

    out.isLater = a.status == 0 || a.status == 429 || a.status >= 500 || a.status == 408 || tooMuch;
    out.error =
        a.status == 0 ? a.error : "GitHub: HTTP " + std::to_string(a.status) + (said.empty() ? "" : " (" + said + ")");

    return out;
}

bool GitHubRunners::enter(const std::string& organization, Reply* failed)
{
    Access& access = m_access[organization];

    if (!access.token.empty() && m_now() < access.until - kTokenSpare)
    {
        return true;
    }

    access = {};

    const std::string own = m_app.token(m_now());

    if (own.empty())
    {
        failed->error = "the GitHub App's key on this machine can't be used";
        return false;
    }

    *failed = ask("GET", "/orgs/" + Url::percentEncode(organization) + "/installation", own);

    if (!failed->ok())
    {
        failed->error += failed->status == 404 ? ": the GitHub App is not installed in this organization" : "";
        return false;
    }

    const std::int64_t installation = failed->json["id"].asInt();
    const Json rights = Json().set("organization_self_hosted_runners", "write");
    *failed = ask("POST", "/app/installations/" + std::to_string(installation) + "/access_tokens", own,
                  Json().set("permissions", rights).dump());

    if (!failed->ok())
    {
        return false;
    }

    const std::string token = failed->json["token"].asString();
    const auto until = base::Time::parseIso(failed->json["expires_at"].asString());

    if (token.empty() || !until || token.find_first_of("\r\n") != std::string::npos)
    {
        *failed =
        {
            0,
            {},
            "GitHub gave no token",
            true
        };

        return false;
    }

    access = { token, *until };

    *failed = {};

    return true;
}

GitHubRunners::Reply GitHubRunners::call(const std::string& organization, const std::string& method,
                                         const std::string& path, const std::string& body)
{
    Reply out;

    for (int i = 0; i < 2; ++i)
    {
        if (!enter(organization, &out))
        {
            return out;
        }

        out = ask(method, "/orgs/" + Url::percentEncode(organization) + "/actions" + path, m_access[organization].token,
                  body);

        if (out.status != 401)
        {
            return out;
        }

        m_access.erase(organization);
    }

    return out;
}

std::optional<GitHubRunners::Group> GitHubRunners::group(const std::string& organization, const std::string& name,
                                                         std::string* why)
{
    Reply failed;
    const auto out = findGroup(organization, name, &failed);
    *why = failed.error;

    return out;
}

std::optional<GitHubRunners::Group> GitHubRunners::findGroup(const std::string& organization, const std::string& name,
                                                             Reply* failed)
{
    for (int page = 1; page <= kPages; ++page)
    {
        const Reply r = call(organization, "GET",
                             "/runner-groups?per_page=" + std::to_string(kPerPage) + "&page=" + std::to_string(page));

        if (!r.ok())
        {
            *failed = r;

            return std::nullopt;
        }

        const auto& list = r.json["runner_groups"].array();

        for (const Json& one : list)
        {
            if (one["name"].asString() == name && one["id"].asInt() > 0)
            {
                return Group
                {
                    one["id"].asInt(),
                    one["allows_public_repositories"].asBool(true)
                };
            }
        }

        if (int(list.size()) < kPerPage)
        {
            break;
        }
    }

    *failed =
    {
        0,
        {},
        "the organization has no runner group named \"" + name + "\"",
        false
    };

    return std::nullopt;
}

RunnerSource::Registration GitHubRunners::join(const std::string& name, const PoolSettings& pool)
{
    const auto refused = [](const Reply& r)
    {
        return Registration
        {
            r.isLater ? Outcome::NotNow : Outcome::Refused,
            0,
            {},
            r.error
        };
    };

    Reply failed;
    const auto into = findGroup(pool.organization, pool.runnerGroup, &failed);

    if (!into)
    {
        return refused(failed);
    }

    Json labels = Json::Array{};

    for (const std::string& label : pool.labels)
    {
        labels.push(label);
    }

    Json body;

    body.set("name", name).set("runner_group_id", double(into->id)).set("labels", std::move(labels));

    const Reply r = call(pool.organization, "POST", "/runners/generate-jitconfig", body.dump());

    if (!r.ok())
    {
        return refused(r);
    }

    m_looks.erase(pool.organization); // what was seen before doesn't have this one

    Registration out
    {
        Outcome::Done,
        r.json["runner"]["id"].asInt(),
        r.json["encoded_jit_config"].asString(),
        {}
    };

    if (out.runner <= 0 || !isSecret(out.secret))
    {
        return { Outcome::Refused, 0, {}, "GitHub's registration can't be read" };
    }

    return out;
}

void GitHubRunners::note(const std::string& organization, const Json& runner)
{
    const std::string version = runner["version"].asString();
    if (isVersion(version) && BuildVm::isName(runner["name"].asString()))
    {
        m_versions[organization] = version;
    }
}

const GitHubRunners::Look* GitHubRunners::lookAt(const std::string& organization)
{
    const auto it = m_looks.find(organization);
    if (it != m_looks.end() && m_now() - it->second.at < kLookLasts && m_now() >= it->second.at)
    {
        return &it->second;
    }

    m_looks.erase(organization);

    Look look;
    look.at = m_now();

    for (int page = 1; page <= kPages; ++page)
    {
        const Reply r = call(organization, "GET",
                             "/runners?per_page=" + std::to_string(kPerPage) + "&page=" + std::to_string(page));

        if (!r.ok() || !r.json["runners"].isArray())
        {
            return nullptr;
        }

        for (const Json& one : r.json["runners"].array())
        {
            if (one["busy"].isBool())
            {
                look.runners[one["name"].asString()] = one["busy"].asBool(false) ? State::Busy : State::There;
                note(organization, one);
            }
        }

        if (int(r.json["runners"].array().size()) < kPerPage)
        {
            break;
        }
    }

    return &(m_looks[organization] = std::move(look));
}

// An error is never "gone": a right that was taken away answers as if there was nothing, too.
RunnerSource::State GitHubRunners::fresh(const std::string& name, const std::string& organization)
{
    const Reply r = call(organization, "GET", "/runners?per_page=100&name=" + Url::percentEncode(name));

    if (!r.ok() || !r.json["runners"].isArray())
    {
        return State::Unknown;
    }

    for (const Json& one : r.json["runners"].array())
    {
        if (one["name"].asString() == name)
        {
            return !one["busy"].isBool() ? State::Unknown : one["busy"].asBool(false) ? State::Busy : State::There;
        }
    }

    return State::Gone;
}

RunnerSource::State GitHubRunners::state(const std::string& name, std::int64_t, const std::string& organization)
{
    const Look* look = lookAt(organization);

    if (!look)
    {
        return State::Unknown;
    }

    const auto it = look->runners.find(name);

    return it != look->runners.end() ? it->second : fresh(name, organization);
}

// What a runner with a job answers isn't written down anywhere, so after any refusal its state is asked for.
RunnerSource::Outcome GitHubRunners::remove(const std::string& name, std::int64_t runner,
                                            const std::string& organization)
{
    if (runner <= 0) // the registration's answer was lost: only the name is known
    {
        const Reply r = call(organization, "GET", "/runners?per_page=100&name=" + Url::percentEncode(name));

        if (!r.ok() || !r.json["runners"].isArray())
        {
            return Outcome::NotNow;
        }

        for (const Json& one : r.json["runners"].array())
        {
            runner = one["name"].asString() == name ? one["id"].asInt() : runner;
        }

        if (runner <= 0)
        {
            return Outcome::Done;
        }
    }

    const Reply r = call(organization, "DELETE", "/runners/" + std::to_string(runner));

    m_looks.erase(organization);

    if (r.ok())
    {
        return Outcome::Done;
    }

    const State now = r.isLater ? State::Unknown : fresh(name, organization);

    return now == State::Gone ? Outcome::Done : now == State::Busy ? Outcome::Busy : Outcome::NotNow;
}

std::optional<base::TimePoint> GitHubRunners::endOfVersion(const std::string& organization)
{
    const auto it = m_versions.find(organization);

    if (it == m_versions.end())
    {
        return std::nullopt;
    }

    const Reply r = call(organization, "GET", "/runners/deprecations/" + it->second);

    return r.ok() ? base::Time::parseIso(r.json["runtime_deprecates_at"].asString()) : std::nullopt;
}

} // namespace updraft::build_pool
