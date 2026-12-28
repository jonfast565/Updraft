#include "updraft/publish/GitHubPublisher.h"

#include "updraft/base/Crypto.h"
#include "updraft/base/Fs.h"
#include "updraft/base/Json.h"
#include "updraft/base/Url.h"
#include "updraft/github/GitHubApi.h"
#include "updraft/github/GitHubClient.h"
#include "updraft/github/GitHubConfig.h"
#include "updraft/io/EventLoop.h"
#include "updraft/io_curl/CurlHttpClient.h"

#include <cctype>

namespace updraft::publish
{

using base::Json;
using Kind = base::Error::Kind;

// The API conventions (URLs, headers, the token's origin rule) are GitHubApi's, shared with the agent's client.
GitHubConfig GitHubPublisher::apiConfig() const
{
    GitHubConfig config;
    config.apiBase = m_config.apiBase;
    config.token = m_config.token;
    config.userAgent = m_config.userAgent;
    config.timeoutMs = m_config.timeoutMs;

    return config;
}

std::string GitHubPublisher::repoPath(const Repo& repo)
{
    return GitHubApi::repoPath({ repo.owner, repo.name });
}

std::string GitHubPublisher::api(const std::string& path) const
{
    return GitHubApi::url(apiConfig(), path);
}

// One exchange on its own loop. The token goes to the API's origin and to GitHub's upload host; nowhere else.
GitHubPublisher::Reply GitHubPublisher::send(const std::string& verb, const std::string& url,
                                             const std::string& contentType, std::string_view body) const
{
    io::HttpRequest req = GitHubApi::request(apiConfig(), url, "application/vnd.github+json");
    req.method = verb;
    req.body = std::string(body);

    const auto target = base::Url::parse(url);
    const auto home = base::Url::parse(m_config.apiBase);

    // only the token of github.com goes to github.com's own upload host; one of another server never does
    const bool ours = home && home->scheme() == "https" && home->host() == "api.github.com";
    const bool uploads =
        ours && target && target->scheme() == "https" && target->host() == "uploads.github.com" && target->port() <= 0;
    if (!m_config.token.empty() && uploads)
    {
        req.setHeader("Authorization", "Bearer " + m_config.token);
    }

    if (!contentType.empty())
    {
        req.setHeader("Content-Type", contentType);
    }

    io::EventLoop loop;
    io::CurlHttpClient client(loop);
    Reply out;
    io::HttpClient::Handlers handlers;

    handlers.onResponse = [&out](const io::HttpResponse& r)
    {
        out.status = r.status;
        return true;
    };

    handlers.onData = [&out](std::string_view chunk)
    {
        out.body.append(chunk);
        return true;
    };

    handlers.onDone = [&](const base::Error* e)
    {
        if (e)
        {
            out.status = 0;
            out.netError = e->message;
        }

        loop.stop();
    };

    const auto call = client.send(std::move(req), std::move(handlers));

    loop.run();
    return out;
}

base::Error GitHubPublisher::httpError(const Reply& r, const std::string& what)
{
    if (r.status == 0)
    {
        return base::Error
        {
            Kind::Network,
            what + ": " + r.netError
        };
    }

    const auto doc = Json::parse(r.body);
    const std::string msg = doc ? (*doc)["message"].asString() : std::string();
    const char* hint = r.status == 401   ? " (bad or missing token)"
                       : r.status == 403 ? " (token lacks write access?)"
                       : r.status == 422 ? " (already exists?)"
                                         : "";
    return base::Error
    {
        r.status == 404 ? Kind::NotFound : Kind::Http,
        what + ": HTTP " + std::to_string(r.status) + " " + msg + hint,
        r.status
    };
}

// The agent's own client, because downloads are redirected to storage that must not see the token.
base::Result<std::string> GitHubPublisher::asset(const ReleaseAsset& a) const
{
    io::EventLoop loop;
    io::CurlHttpClient http(loop);
    GitHubClient client(apiConfig(), http);

    base::Result<std::string> out = base::Error
    {
        Kind::Network,
        "no answer"
    };

    const auto callback = [&](base::Result<std::string> r)
    {
        out = std::move(r);
        loop.stop();
    };

    client.fetchAsset(a, callback);
    loop.run();
    return out;
}

std::optional<base::Error> GitHubPublisher::addManifests(const Json& page, std::vector<Manifest>* out) const
{
    for (const Json& entry : page.array())
    {
        const auto release = GitHubClient::parseRelease(entry);

        if (!release || release->draft)
        {
            continue;
        }

        for (const ReleaseDocuments& found : ReleaseDocuments::all(*release))
        {
            if (const auto error = addManifest(release->tag, found, out))
            {
                return error;
            }
        }
    }

    return std::nullopt;
}

std::optional<base::Error> GitHubPublisher::addManifest(const std::string& tag, const ReleaseDocuments& found,
                                                        std::vector<Manifest>* out) const
{
    const auto manifest = asset(*found.manifest);

    if (!manifest)
    {
        return manifest.error();
    }

    const auto signature = asset(*found.signature);

    if (!signature)
    {
        return signature.error();
    }

    out->push_back({ tag, *manifest, *signature });
    return std::nullopt;
}

base::Result<std::vector<GitHubPublisher::Manifest>> GitHubPublisher::manifests(const Repo& repo) const
{
    constexpr int kPage = 100;
    constexpr int kMaxPages = 50;
    std::vector<Manifest> out;
    for (int page = 1; page <= kMaxPages; ++page)
    {
        const Reply reply =
            send("GET",
                 api(repoPath(repo) + "/releases?per_page=" + std::to_string(kPage) + "&page=" + std::to_string(page)),
                 {}, {});
        const auto list = reply.status == 200 ? Json::parse(reply.body) : std::nullopt;

        if (!list || !list->isArray())
        {
            return httpError(reply, "releases of " + repo.owner + "/" + repo.name);
        }

        if (const auto error = addManifests(*list, &out))
        {
            return *error;
        }

        if (list->size() < std::size_t(kPage))
        {
            return out;
        }
    }

    return base::Error
    {
        Kind::Http,
        repo.owner + "/" + repo.name + " has too many releases"
    };
}

base::Result<GitHubPublisher::CreatedRelease> GitHubPublisher::createRelease(const Repo& repo, const std::string& tag,
                                                                             const std::string& title,
                                                                             const std::string& notes, bool prerelease)
{
    Json body;

    body.set("tag_name", tag)
        .set("name", title.empty() ? tag : title)
        .set("body", notes)
        .set("draft", false)
        .set("prerelease", prerelease);

    const Reply reply = send("POST", api(repoPath(repo) + "/releases"), "application/json", body.dump());

    if (reply.status != 201)
    {
        return httpError(reply, "creating release " + tag);
    }

    const auto parsed = Json::parse(reply.body);
    CreatedRelease release;
    release.id = parsed ? (*parsed)["id"].asInt() : 0;
    release.tag = parsed && (*parsed)["tag_name"].isString() ? (*parsed)["tag_name"].asString() : tag;
    const std::string up = parsed ? (*parsed)["upload_url"].asString() : std::string();
    release.uploadUrl = up.substr(0, up.find('{')); // without the "{?name,label}" URI template

    if (release.id == 0 || !base::Url::parse(release.uploadUrl))
    {
        return base::Error
        {
            Kind::Parse,
            "unexpected release response"
        };
    }

    return release;
}

base::Result<std::int64_t> GitHubPublisher::uploadAsset(const CreatedRelease& release, const std::string& name,
                                                        std::string_view data)
{
    const Reply reply =
        send("POST", release.uploadUrl + "?name=" + GitHubApi::encode(name), "application/octet-stream", data);

    if (reply.status != 201)
    {
        return httpError(reply, "uploading " + name);
    }

    const auto parsed = Json::parse(reply.body);

    return parsed ? (*parsed)["id"].asInt() : std::int64_t(0);
}

base::Result<std::string> GitHubPublisher::putFile(const Repo& repo, const std::string& path, const std::string& branch,
                                                   std::string_view data, const std::string& message)
{
    const std::string url = api(repoPath(repo) + "/contents/" + GitHubApi::encode(path, true));
    const Reply cur = send("GET", branch.empty() ? url : url + "?ref=" + GitHubApi::encode(branch), {}, {});

    if (cur.status != 200 && cur.status != 404)
    {
        return httpError(cur, "reading " + path);
    }

    const auto existing = cur.status == 200 ? Json::parse(cur.body) : std::nullopt;
    Json body;

    body.set("message", message).set("content", base::Crypto::toBase64(data));

    if (!branch.empty())
    {
        body.set("branch", branch);
    }

    if (existing && !(*existing)["sha"].asString().empty())
    {
        body.set("sha", (*existing)["sha"].asString()); // update, guarded by the blob just read
    }

    const Reply reply = send("PUT", url, "application/json", body.dump());

    if (reply.status != 200 && reply.status != 201)
    {
        return httpError(reply, "writing " + path);
    }

    const auto parsed = Json::parse(reply.body);

    return parsed ? (*parsed)["content"]["sha"].asString() : std::string();
}

base::Result<std::optional<std::string>> GitHubPublisher::readFile(const Repo& repo, const std::string& path,
                                                                   const std::string& branch) const
{
    io::EventLoop loop;
    io::CurlHttpClient http(loop);
    GitHubClient gh(apiConfig(), http);
    std::optional<base::Result<FetchedFile>> res;

    const auto callback = [&](base::Result<FetchedFile> r)
    {
        res.emplace(std::move(r));
        loop.stop();
    };

    gh.fetchFile({ repo.owner, repo.name }, path, branch, {}, callback);

    if (!res)
    {
        loop.run();
    }

    if (*res)
    {
        return std::optional((*res)->bytes);
    }

    return res->error().kind == Kind::NotFound ? base::Result<std::optional<std::string>>(std::nullopt)
                                               : base::Result<std::optional<std::string>>(res->error());
}

base::Result<GitHubPublisher::CreatedRelease>
GitHubPublisher::publishRelease(const Repo& repo, const Upload& u, const std::function<void(const std::string&)>& step)
{
    const auto rel = createRelease(repo, u.tag, u.title, u.notes, u.prerelease);

    if (!rel)
    {
        return rel;
    }

    const auto incomplete = [&](const std::string& why)
    {
        return base::Error
        {
            Kind::Io,
            why + " The release " + u.tag + " is incomplete: delete it on GitHub and try again."
        };
    };

    for (const std::string& path : u.files)
    {
        const auto data = base::Fs::readFile(path, std::size_t(8) << 30);
        const std::string name = base::Fs::utf8(base::Fs::path(path).filename());

        if (!data)
        {
            return incomplete("Can't read " + path + ".");
        }

        if (step)
        {
            step("Uploading " + name);
        }

        if (const auto up = uploadAsset(*rel, name, *data); !up)
        {
            return incomplete(up.error().message + ".");
        }
    }

    for (const auto& [name, bytes] :
    {
        std::pair{ u.manifestName, &u.manifest },
        std::pair{ u.manifestName + ReleaseDocuments::kSignature, &u.signature }
    })
    {
        if (const auto up = uploadAsset(*rel, name, *bytes); !up)
        {
            return incomplete(up.error().message + ".");
        }
    }

    return rel;
}

} // namespace updraft::publish
