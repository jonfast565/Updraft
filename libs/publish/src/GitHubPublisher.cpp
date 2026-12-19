#include "updraft/publish/GitHubPublisher.h"

#include "updraft/base/Crypto.h"
#include "updraft/base/Json.h"
#include "updraft/base/Url.h"
#include "updraft/io/EventLoop.h"
#include "updraft/io_curl/CurlHttpClient.h"

#include <cctype>

namespace updraft::publish {

using base::Json;
using Kind = base::Error::Kind;

std::string GitHubPublisher::percentEncode(std::string_view s, bool keepSlash)
{
    static constexpr char kHex[] = "0123456789ABCDEF";
    std::string out;
    for (const char ch : s) {
        const auto c = static_cast<unsigned char>(ch);
        const bool plain = std::isalnum(c) || c == '-' || c == '.' || c == '_' || c == '~' || (keepSlash && c == '/');
        if (plain) { out += ch; continue; }
        out += '%';
        out += kHex[c >> 4];
        out += kHex[c & 15];
    }
    return out;
}

std::string GitHubPublisher::api(const std::string &path) const
{
    std::string base = m_config.apiBase;
    while (!base.empty() && base.back() == '/') base.pop_back();
    return base + path;
}

// One exchange on its own loop. The token goes to the API's origin and to GitHub's upload host; nowhere else.
GitHubPublisher::Reply GitHubPublisher::send(const std::string &verb, const std::string &url, const std::string &contentType,
                                             std::string_view body) const
{
    io::HttpRequest req;
    req.method = verb;
    req.url = url;
    req.body = std::string(body);
    req.setHeader("Accept", "application/vnd.github+json");
    req.setHeader("User-Agent", m_config.userAgent);
    req.setHeader("X-GitHub-Api-Version", "2022-11-28");
    const auto target = base::Url::parse(url), apiBase = base::Url::parse(m_config.apiBase);
    const bool sameOrigin = target && apiBase && base::Url::sameOrigin(*target, *apiBase);
    const bool uploads = target && target->scheme() == "https" && target->host() == "uploads.github.com";
    if (!m_config.token.empty() && (sameOrigin || uploads)) req.setHeader("Authorization", "Bearer " + m_config.token);
    if (!contentType.empty()) req.setHeader("Content-Type", contentType);
    req.timeoutMs = m_config.timeoutMs;

    io::EventLoop loop;
    io::CurlHttpClient client(loop);
    Reply out;
    io::HttpClient::Handlers h;
    h.onResponse = [&out](const io::HttpResponse &r) { out.status = r.status; return true; };
    h.onData = [&out](std::string_view chunk) { out.body.append(chunk); return true; };
    h.onDone = [&](const base::Error *e) {
        if (e) {
            out.status = 0;
            out.netError = e->message;
        }
        loop.stop();
    };
    const auto call = client.send(std::move(req), std::move(h));
    loop.run();
    return out;
}

base::Error GitHubPublisher::httpError(const Reply &r, const std::string &what)
{
    if (r.status == 0) return base::Error{Kind::Network, what + ": " + r.netError};
    const auto doc = Json::parse(r.body);
    const std::string msg = doc ? (*doc)["message"].asString() : std::string();
    const char *hint = r.status == 401 ? " (bad or missing token)" : r.status == 403 ? " (token lacks write access?)"
                     : r.status == 422 ? " (already exists?)" : "";
    return base::Error{r.status == 404 ? Kind::NotFound : Kind::Http, what + ": HTTP " + std::to_string(r.status) + " " + msg + hint, r.status};
}

base::Result<GitHubPublisher::CreatedRelease> GitHubPublisher::createRelease(const Repo &repo, const std::string &tag, const std::string &title,
                                                                             const std::string &notes, bool prerelease)
{
    Json body;
    body.set("tag_name", tag).set("name", title.empty() ? tag : title).set("body", notes).set("draft", false).set("prerelease", prerelease);
    const Reply r = send("POST", api(repoPath(repo) + "/releases"), "application/json", body.dump());
    if (r.status != 201) return httpError(r, "creating release " + tag);
    const auto o = Json::parse(r.body);
    CreatedRelease c;
    c.id = o ? (*o)["id"].asInt() : 0;
    c.tag = o && (*o)["tag_name"].isString() ? (*o)["tag_name"].asString() : tag;
    const std::string up = o ? (*o)["upload_url"].asString() : std::string();
    c.uploadUrl = up.substr(0, up.find('{'));   // without the "{?name,label}" URI template
    if (c.id == 0 || !base::Url::parse(c.uploadUrl)) return base::Error{Kind::Parse, "unexpected release response"};
    return c;
}

base::Result<std::int64_t> GitHubPublisher::uploadAsset(const CreatedRelease &release, const std::string &name, std::string_view data)
{
    const Reply r = send("POST", release.uploadUrl + "?name=" + percentEncode(name, false), "application/octet-stream", data);
    if (r.status != 201) return httpError(r, "uploading " + name);
    const auto o = Json::parse(r.body);
    return o ? (*o)["id"].asInt() : std::int64_t(0);
}

base::Result<std::string> GitHubPublisher::putFile(const Repo &repo, const std::string &path, const std::string &branch, std::string_view data,
                                                   const std::string &message)
{
    const std::string url = api(repoPath(repo) + "/contents/" + percentEncode(path, true));
    const Reply cur = send("GET", branch.empty() ? url : url + "?ref=" + percentEncode(branch, false), {}, {});
    if (cur.status != 200 && cur.status != 404) return httpError(cur, "reading " + path);
    const auto existing = cur.status == 200 ? Json::parse(cur.body) : std::nullopt;
    Json body;
    body.set("message", message).set("content", base::Crypto::toBase64(data));
    if (!branch.empty()) body.set("branch", branch);
    if (existing && !(*existing)["sha"].asString().empty()) body.set("sha", (*existing)["sha"].asString());   // update, guarded by the blob just read
    const Reply r = send("PUT", url, "application/json", body.dump());
    if (r.status != 200 && r.status != 201) return httpError(r, "writing " + path);
    const auto o = Json::parse(r.body);
    return o ? (*o)["content"]["sha"].asString() : std::string();
}

} // namespace updraft::publish
