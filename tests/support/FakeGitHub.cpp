#include "FakeGitHub.h"

#include "JsonOps.h"
#include "TextOps.h"
#include "updraft/base/Crypto.h"
#include "updraft/base/Text.h"

#include <algorithm>
#include <chrono>
#include <regex>

namespace updraft::test
{

namespace
{

constexpr std::string_view kNotFound = R"({"message":"Not Found"})";

} // namespace

std::int64_t FakeGitHub::number(const std::string& s)
{
    bool ok = false;
    const auto textOps = TextOps::toInt(s, &ok);

    return ok ? textOps : 0;
}

FakeGitHub::FakeGitHub()
    : m_server(std::make_unique<TestHttpServer>(
          [this](const Conn& c, const TestHttpServer::Request& r)
          {
              handle(c, r);
          }))
{}

FakeGitHub::~FakeGitHub()
{
    m_server.reset(); // first: its thread uses the rest
}

bool FakeGitHub::start()
{
    return m_server->start();
}

Url FakeGitHub::baseUrl() const
{
    return Url("http://127.0.0.1:" + std::to_string(m_server->port()));
}

Url FakeGitHub::altBaseUrl() const
{
    return Url("http://localhost:" + std::to_string(m_server->port()));
}

void FakeGitHub::addRelease(const std::string& owner, const std::string& repo, const std::string& tag, bool prerelease)
{
    std::lock_guard lock(m_server->mutex());

    addReleaseLocked(owner, repo, tag, prerelease);
}

void FakeGitHub::addReleaseLocked(const std::string& owner, const std::string& repo, const std::string& tag,
                                  bool prerelease)
{
    for (const Rel& r : m_releases)
    {
        if (r.owner == owner && r.repo == repo && r.tag == tag)
        {
            return;
        }
    }

    m_releases.insert(m_releases.begin(), Rel
    {
        m_nextId++,
        owner,
        repo,
        tag,
        prerelease,
        {}
    });
}

std::int64_t FakeGitHub::addAsset(const std::string& owner, const std::string& repo, const std::string& tag,
                                  const std::string& name, const std::string& data)
{
    std::lock_guard lock(m_server->mutex());

    return addAssetLocked(owner, repo, tag, name, data);
}

void FakeGitHub::replaceAsset(const std::string& owner, const std::string& repo, const std::string& tag,
                              const std::string& name, const std::string& data)
{
    std::lock_guard lock(m_server->mutex());

    const auto isOld = [&](std::int64_t id)
    {
        return m_assets.at(id).name == name;
    };

    for (Rel& r : m_releases)
    {
        if (r.owner == owner && r.repo == repo && r.tag == tag)
        {
            std::erase_if(r.assets, isOld);
        }
    }

    addAssetLocked(owner, repo, tag, name, data);
}

std::int64_t FakeGitHub::addAssetLocked(const std::string& owner, const std::string& repo, const std::string& tag,
                                        const std::string& name, const std::string& data)
{
    addReleaseLocked(owner, repo, tag, false);

    const std::int64_t id = m_nextId++;

    m_assets[id] = Asset
    {
        id,
        owner,
        repo,
        tag,
        name,
        data
    };

    for (Rel& r : m_releases)
    {
        if (r.owner == owner && r.repo == repo && r.tag == tag)
        {
            r.assets.push_back(id);
        }
    }

    return id;
}

void FakeGitHub::setFile(const std::string& owner, const std::string& repo, const std::string& path,
                         const std::string& data)
{
    std::lock_guard lock(m_server->mutex());

    m_files[owner + '/' + repo + '/' + path] = data;
}

void FakeGitHub::setPrivate(const std::string& ownerAndRepo, bool on)
{
    std::lock_guard lock(m_server->mutex());

    on ? void(m_private.insert(ownerAndRepo)) : void(m_private.erase(ownerAndRepo));
}

bool FakeGitHub::mayRead(const Conn& c, const Recorded& req, const std::string& ownerAndRepo) const
{
    const auto auth = req.headers.find("authorization");
    const bool named = auth != req.headers.end();

    if (named && !requiredToken.empty() && auth->second != "Bearer " + requiredToken)
    {
        reply(c, 401, R"({"message":"Bad credentials"})");
        return false;
    }

    if (named || !m_private.contains(ownerAndRepo))
    {
        return true;
    }

    reply(c, 404, kNotFound);
    return false;
}

std::string FakeGitHub::assetData(std::int64_t id) const
{
    std::lock_guard lock(m_server->mutex());
    const auto it = m_assets.find(id);

    return it == m_assets.end() ? std::string() : it->second.data;
}

std::string FakeGitHub::fileData(const std::string& owner, const std::string& repo, const std::string& path) const
{
    std::lock_guard lock(m_server->mutex());
    const auto it = m_files.find(owner + '/' + repo + '/' + path);

    return it == m_files.end() ? std::string() : it->second;
}

std::vector<std::string> FakeGitHub::assetNames(const std::string& owner, const std::string& repo,
                                                const std::string& tag) const
{
    std::lock_guard lock(m_server->mutex());
    std::vector<std::string> out;

    for (const auto& [id, a] : m_assets)
    {
        if (a.owner == owner && a.repo == repo && a.tag == tag)
        {
            out.push_back(a.name);
        }
    }

    return out;
}

std::vector<FakeGitHub::Recorded> FakeGitHub::requests() const
{
    std::lock_guard lock(m_requestsMutex);

    return m_requests;
}

std::vector<FakeGitHub::Recorded> FakeGitHub::requestsMatching(std::string_view prefix) const
{
    std::vector<Recorded> out;

    for (const auto& r : requests())
    {
        if (r.target.starts_with(prefix))
        {
            out.push_back(r);
        }
    }

    return out;
}

FakeGitHub::Headers FakeGitHub::rateHeaders() const
{
    const auto now =
        std::chrono::duration_cast<std::chrono::seconds>(std::chrono::system_clock::now().time_since_epoch()).count();
    return
    {
        { "X-RateLimit-Limit", "5000" },
        { "X-RateLimit-Remaining", std::to_string(std::max(0, rateLimitRemaining.load())) },
        { "X-RateLimit-Reset", std::to_string(now + 3600) }
    };
}

void FakeGitHub::reply(const Conn& c, int status, std::string_view body, Headers headers)
{
    std::string out = TestHttpServer::statusLine(status);

    headers.emplace_back("Content-Length", std::to_string(body.size()));
    headers.emplace_back("Connection", "close");

    for (const auto& [k, v] : headers)
    {
        out += k + ": " + v + "\r\n";
    }

    out += "\r\n";
    out += body;
    c->write(out);
    c->close();
}

void FakeGitHub::replyJson(const Conn& c, const Recorded& req, const std::string& json, Headers extra)
{
    const std::string etag = '"' + base::Crypto::sha256Hex(json).substr(0, 16) + '"';

    for (auto& h : rateHeaders())
    {
        extra.push_back(std::move(h));
    }

    extra.emplace_back("ETag", etag);

    const auto inm = req.headers.find("if-none-match");
    if (inm != req.headers.end() && inm->second == etag)
    {
        // 304s don't consume rate limit on GitHub, and need not repeat Link.
        const auto matches = [](const auto& h)
        {
            return h.first == "Link";
        };

        std::erase_if(extra, matches);
        reply(c, 304, {}, extra);
        return;
    }

    --rateLimitRemaining;
    extra.emplace_back("Content-Type", "application/json");
    reply(c, 200, json, extra);
}

std::string FakeGitHub::releaseJson(const Rel& r) const
{
    base::Json assets = JsonOps::array();

    for (const std::int64_t id : r.assets)
    {
        const Asset& asset = m_assets.at(id);

        assets.push(JsonOps::object(
        {
            { "id", asset.id },
            { "name", asset.name },
            { "size", std::int64_t(asset.data.size()) },
            { "content_type", "application/octet-stream" },
            {
                "url", baseUrl().toString() + "/repos/" + asset.owner + '/' + asset.repo + "/releases/assets/" +
                           std::to_string(asset.id)
            },
            { "browser_download_url", altBaseUrl().toString() + "/dl/" + std::to_string(asset.id) },
        }));
    }

    return JsonOps::object(
    {
        { "id", r.id },
        { "tag_name", r.tag },
        { "name", r.tag },
        { "draft", false },
        { "prerelease", r.prerelease },
        { "published_at", "2026-12-01T10:00:00Z" },
        { "assets", assets }
    })
        .dump();
}

std::string FakeGitHub::sha40(std::string_view data)
{
    return base::Crypto::sha256Hex(data).substr(0, 40);
}

std::string FakeGitHub::queryValue(const std::string& query, std::string_view name)
{
    for (const std::string& item : base::Text::split(query, '&'))
    {
        const auto eq = item.find('=');
        if (item.substr(0, eq) == name)
        {
            return eq == std::string::npos ? std::string() : Url::fromPercentEncoding(item.substr(eq + 1));
        }
    }

    return {};
}

void FakeGitHub::handle(const Conn& c, const TestHttpServer::Request& r)
{
    Recorded req
    {
        r.method,
        r.target,
        { r.headers.begin(), r.headers.end() },
        r.body
    };

    {
        std::lock_guard lock(m_requestsMutex);

        m_requests.push_back(req);
    }

    if (failNext > 0)
    {
        --failNext;
        reply(c, 500, R"({"message":"injected failure"})");
        return;
    }

    const auto found = req.target.find('?');
    const std::string path = req.target.substr(0, found);
    const std::string query = found == std::string::npos ? std::string() : req.target.substr(found + 1);

    if (const auto raw = rawResponses.find(Url::fromPercentEncoding(path)); raw != rawResponses.end())
    {
        c->write(raw->second);
        c->close();
        return;
    }

    const bool isWrite = req.method == "POST" || req.method == "PUT";
    const auto auth = req.headers.find("authorization");
    if (isWrite && !requiredToken.empty() && (auth == req.headers.end() || auth->second != "Bearer " + requiredToken))
    {
        reply(c, 401, R"({"message":"Bad credentials"})");
        return;
    }

    if (!route(c, req, path, query))
    {
        reply(c, 404, kNotFound);
    }
}

bool FakeGitHub::route(const Conn& c, const Recorded& req, const std::string& path, const std::string& query)
{
    static const std::regex uploadRe(R"(^/uploads/repos/([^/]+)/([^/]+)/releases/(\d+)/assets$)");
    static const std::regex dlRe(R"(^/dl/(\d+)$)");
    static const std::regex repoRe(R"(^/repos/([^/]+)/([^/]+)/(.*)$)");
    std::smatch match;

    if (std::regex_match(path, match, uploadRe) && req.method == "POST")
    {
        upload(c, req, match[1], match[2], number(match[3]), query);
        return true;
    }

    if (std::regex_match(path, match, dlRe))
    {
        serveDl(c, req, number(match[1]));
        return true;
    }

    static const std::regex rawRe(R"(^/raw/([^/]+)/([^/]+)/([^/]+)/(.*)$)");
    if (std::regex_match(path, match, rawRe))
    {
        const std::string repo = match[1].str() + '/' + match[2].str();
        if (mayRead(c, req, repo))
        {
            const auto file = m_files.find(repo + '/' + Url::fromPercentEncoding(match[4].str()));

            file == m_files.end() ? reply(c, 404, kNotFound) : reply(c, 200, file->second);
        }

        return true;
    }

    if (!std::regex_match(path, match, repoRe))
    {
        return false;
    }

    if (rateLimitRemaining <= 0)
    {
        reply(c, 403, R"({"message":"API rate limit exceeded"})", rateHeaders());
        return true;
    }

    if (!mayRead(c, req, match[1].str() + '/' + match[2].str()))
    {
        return true;
    }

    return repoRoute(c, req, match[1], match[2], match[3], path, query);
}

bool FakeGitHub::repoRoute(const Conn& c, const Recorded& req, const std::string& owner, const std::string& repo,
                           const std::string& rest, const std::string& path, const std::string& query)
{
    const std::string key =
        owner + '/' + repo + '/' + Url::fromPercentEncoding(rest.size() > 9 ? rest.substr(9) : std::string());

    if (rest == "releases" && req.method == "POST")
    {
        createRelease(c, req, owner, repo);
        return true;
    }

    if (rest.starts_with("contents/") && req.method == "PUT")
    {
        putContents(c, req, key);
        return true;
    }

    if (rest == "releases")
    {
        listReleases(c, req, owner, repo, path, query);
        return true;
    }

    if (rest == "releases/latest" || rest.starts_with("releases/tags/"))
    {
        const std::string tag =
            rest.starts_with("releases/tags/") ? Url::fromPercentEncoding(rest.substr(14)) : std::string();
        for (const Rel& r : m_releases)
        {
            if (r.owner == owner && r.repo == repo && (tag.empty() ? !r.prerelease : r.tag == tag))
            {
                replyJson(c, req, releaseJson(r));
                return true;
            }
        }

        reply(c, 404, kNotFound, rateHeaders());
        return true;
    }

    static const std::regex assetRe(R"(^releases/assets/(\d+)$)");
    std::smatch am;
    if (std::regex_match(rest, am, assetRe))
    {
        const std::int64_t id = number(am[1]);
        const auto accept = req.headers.find("accept");
        if (!m_assets.count(id))
        {
            reply(c, 404, kNotFound);
        }
        else if (accept != req.headers.end() &&
                 accept->second == "application/octet-stream") // like GitHub: storage on another origin
        {
            reply(c, 302, {}, { { "Location", altBaseUrl().toString() + "/dl/" + std::to_string(id) } });
        }
        else
        {
            reply(c, 200, "{}");
        }

        return true;
    }

    if (rest.starts_with("contents/"))
    {
        getContents(c, req, key);
        return true;
    }

    return false;
}

void FakeGitHub::upload(const Conn& c, const Recorded& req, const std::string& owner, const std::string& repo,
                        std::int64_t id, const std::string& query)
{
    std::string tag;

    for (const Rel& r : m_releases)
    {
        if (r.id == id && r.owner == owner && r.repo == repo)
        {
            tag = r.tag;
        }
    }

    const std::string name = queryValue(query, "name");

    if (tag.empty() || name.empty())
    {
        reply(c, 404, kNotFound);
        return;
    }

    const std::int64_t asset = addAssetLocked(owner, repo, tag, name, req.body);

    reply(c, 201, JsonOps::object({ { "id", asset }, { "name", name } }).dump(),
          { { "Content-Type", "application/json" } });
}

void FakeGitHub::createRelease(const Conn& c, const Recorded& req, const std::string& owner, const std::string& repo)
{
    const base::Json ops = JsonOps::parse(req.body);
    const std::string tag = ops["tag_name"].asString();

    if (tag.empty())
    {
        reply(c, 422, R"({"message":"tag_name is required"})");
        return;
    }

    for (const Rel& r : m_releases)
    {
        if (r.owner == owner && r.repo == repo && r.tag == tag)
        {
            reply(c, 422, R"({"message":"Validation Failed: already_exists"})");
            return;
        }
    }

    addReleaseLocked(owner, repo, tag, ops["prerelease"].asBool());

    const Rel& made = m_releases.front();
    base::Json json = JsonOps::parse(releaseJson(made));

    json.set("upload_url", baseUrl().toString() + "/uploads/repos/" + owner + '/' + repo + "/releases/" +
                               std::to_string(made.id) + "/assets{?name,label}");
    reply(c, 201, json.dump(), { { "Content-Type", "application/json" } });
}

void FakeGitHub::putContents(const Conn& c, const Recorded& req, const std::string& key)
{
    const base::Json ops = JsonOps::parse(req.body);
    const std::string data = TextOps::fromBase64(ops["content"].asString());
    const auto it = m_files.find(key);
    const bool exists = it != m_files.end();
    const std::string sha = ops["sha"].asString();

    if (exists && sha.empty())
    {
        reply(c, 422, R"({"message":"\"sha\" wasn't supplied."})");
        return;
    }

    if (exists && sha != sha40(it->second))
    {
        reply(c, 409, R"({"message":"does not match"})");
        return;
    }

    m_files[key] = data;
    reply(c, exists ? 200 : 201, JsonOps::object({ { "content", JsonOps::object({ { "sha", sha40(data) } }) } }).dump(),
          { { "Content-Type", "application/json" } });
}

void FakeGitHub::listReleases(const Conn& c, const Recorded& req, const std::string& owner, const std::string& repo,
                              const std::string& path, const std::string& query)
{
    std::vector<const Rel*> rels;

    for (const Rel& r : m_releases)
    {
        if (r.owner == owner && r.repo == repo)
        {
            rels.push_back(&r);
        }
    }

    const std::string perPage = queryValue(query, "per_page");
    const int per = std::min(perPage.empty() ? 30 : int(number(perPage)), pageSize.load());
    const int page = std::max(1, int(number(queryValue(query, "page"))));
    std::string arr = "[";

    for (int i = (page - 1) * per; i < std::min<int>(int(rels.size()), page * per); ++i)
    {
        if (arr.size() > 1)
        {
            arr += ',';
        }

        arr += releaseJson(*rels[std::size_t(i)]);
    }

    arr += ']';

    Headers extra;

    if (page * per < int(rels.size()))
    {
        const std::string next =
            baseUrl().toString() + path + "?per_page=" + std::to_string(per) + "&page=" + std::to_string(page + 1);

        extra.emplace_back("Link", "<" + next + ">; rel=\"next\"");
    }

    replyJson(c, req, arr, extra);
}

void FakeGitHub::getContents(const Conn& c, const Recorded& req, const std::string& key)
{
    const auto it = m_files.find(key);

    if (it == m_files.end())
    {
        reply(c, 404, kNotFound, rateHeaders());
        return;
    }

    const auto accept = req.headers.find("accept");
    if (accept == req.headers.end() || accept->second.find("raw") == std::string::npos)
    {
        // metadata, as publishers read the sha
        reply(
            c, 200,
            JsonOps::object({ { "sha", sha40(it->second) }, { "content", base::Crypto::toBase64(it->second) } }).dump(),
            { { "Content-Type", "application/json" } });
        return;
    }

    replyJson(c, req, it->second);
}

void FakeGitHub::serveDl(const Conn& c, const Recorded& req, std::int64_t id)
{
    const auto asset = m_assets.find(id);

    if (asset == m_assets.end())
    {
        reply(c, 404, "not found");
        return;
    }

    std::string data = asset->second.data;

    if (!corruptDlAt.empty())
    {
        const auto pos = std::size_t(number(corruptDlAt));
        if (pos < data.size())
        {
            data[pos] = char(data[pos] ^ 0xFF);
        }

        corruptDlAt.clear();
    }

    const std::int64_t total = std::int64_t(data.size());
    std::int64_t start = 0;
    std::int64_t end = total; // one past the last
    int status = 200;

    Headers headers
    {
        {
            "Content-Type",
            "application/octet-stream"
        },
        {
            "Accept-Ranges",
            "bytes"
        }
    };

    static const std::regex rangeRe(R"(^bytes=(\d+)-(\d*)$)");
    std::smatch match;
    const auto range = req.headers.find("range");
    if (range != req.headers.end() && std::regex_match(range->second, match, rangeRe) && honorRange)
    {
        start = number(match[1]);

        if (start >= total)
        {
            reply(c, 416, {}, { { "Content-Range", "bytes */" + std::to_string(total) } });
            return;
        }

        if (match[2].length() > 0)
        {
            end = std::min(total, number(match[2]) + 1);
        }

        status = 206;
        headers.emplace_back("Content-Range", "bytes " + std::to_string(start) + '-' + std::to_string(end - 1) + '/' +
                                                  std::to_string(total));
    }

    auto body = std::make_shared<const std::string>(data.substr(std::size_t(start), std::size_t(end - start)));

    std::int64_t dropAt = -1;

    if (dropDlAfter >= 0 && dropDlTimes > 0)
    {
        dropAt = dropDlAfter;

        if (--dropDlTimes == 0)
        {
            dropDlAfter = -1;
        }
    }

    std::string head = TestHttpServer::statusLine(status);

    headers.emplace_back("Content-Length", std::to_string(body->size()));
    headers.emplace_back("Connection", "close");

    for (const auto& [k, v] : headers)
    {
        head += k + ": " + v + "\r\n";
    }

    head += "\r\n";

    const Conn open = c; // a client that hangs up takes it off the server's list

    open->write(head);

    if (stallDlAfter >= 0)
    {
        open->write(body->substr(0, std::size_t(stallDlAfter.load())));
        stallDlAfter = -1;
        return; // silence: the connection stays open and nothing more comes
    }

    // A drop is a graceful close (FIN) before Content-Length is reached: the client sees a short body.
    const std::size_t limit = dropAt >= 0 ? std::min<std::size_t>(std::size_t(dropAt), body->size()) : body->size();

    if (throttleBytesPerSec <= 0)
    {
        open->write(std::string_view(*body).substr(0, limit));
        open->close();
        return;
    }

    paced(open, body, 0, limit, std::size_t(std::max<std::int64_t>(1, throttleBytesPerSec / 20)));
}

// A slice of the body every 50 ms, then the close.
void FakeGitHub::paced(const Conn& c, std::shared_ptr<const std::string> body, std::size_t offset, std::size_t limit,
                       std::size_t slice)
{
    auto sendSlice = [this, c, body, offset, limit, slice]
    {
        const std::size_t n = std::min(slice, limit - offset);

        if (n > 0)
        {
            c->write(std::string_view(*body).substr(offset, n));
        }

        if (offset + n >= limit)
        {
            c->close();
            return;
        }

        paced(c, body, offset + n, limit, slice);
    };

    c->after(std::chrono::milliseconds(50), std::move(sendSlice));
}

} // namespace updraft::test
