// +--------------------------------------------------------------------------------------------------+
// | File:        FakeGitHub.h                                                                        |
// | Description: Minimal HTTP/1.1 server emulating the parts of the GitHub REST API Updraft uses:    |
// |              GET /repos/{o}/{r}/releases[?per_page&page] (Link pagination, ETag/304) GET         |
// |              /repos/{o}/{r}/releases/latest | /tags/{tag} GET                                    |
// |              /repos/{o}/{r}/releases/assets/{id} (Accept: octet-stream -> 302 to /dl/{id} on     |
// |              altBaseUrl()) GET /repos/{o}/{r}/contents/{path} (Accept:                           |
// |              application/vnd.github.raw) GET /raw/{o}/{r}/{ref}/{path} (as                       |
// |              raw.githubusercontent.com: no limit) GET /dl/{id} (Range support) POST              |
// |              /repos/{o}/{r}/releases (create; 422 if the tag exists) POST                        |
// |              /uploads/repos/{o}/{r}/releases/{id}/assets?name= (upload) PUT                      |
// |              /repos/{o}/{r}/contents/{path} (create/update with blob-sha guard; 409 on a stale   |
// |              sha) with fault injection (5xx, mid-body drops, throttling, rate limiting).         |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-29                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "TestHttpServer.h"
#include "Url.h"

#include <atomic>
#include <cstddef>
#include <cstdint>
#include <map>
#include <memory>
#include <mutex>
#include <set>
#include <string>
#include <string_view>
#include <unordered_map>
#include <utility>
#include <vector>

namespace updraft::test
{

// Minimal HTTP/1.1 server emulating the parts of the GitHub REST API Updraft uses:
//   GET /repos/{o}/{r}/releases[?per_page&page]   (Link pagination, ETag/304)
//   GET /repos/{o}/{r}/releases/latest | /tags/{tag}
//   GET /repos/{o}/{r}/releases/assets/{id}       (Accept: octet-stream -> 302 to /dl/{id} on altBaseUrl())
//   GET /repos/{o}/{r}/contents/{path}            (Accept: application/vnd.github.raw)
//   GET /raw/{o}/{r}/{ref}/{path}                 (as raw.githubusercontent.com: no limit)
//   GET /dl/{id}                                  (Range support)
//   POST /repos/{o}/{r}/releases                  (create; 422 if the tag exists)
//   POST /uploads/repos/{o}/{r}/releases/{id}/assets?name=   (upload)
//   PUT  /repos/{o}/{r}/contents/{path}           (create/update with blob-sha guard; 409 on a stale sha)
// with fault injection (5xx, mid-body drops, throttling, rate limiting). Every request is recorded. It serves on its
// own thread; the setters and getters below lock against it, and the plain knobs are set before the requests that use
// them.
class FakeGitHub
{
public:
    struct Recorded
    {
        std::string method;
        std::string target;
        std::unordered_map<std::string, std::string> headers; // lower-case names
        std::string body;
    };

    FakeGitHub();
    ~FakeGitHub();
    FakeGitHub(const FakeGitHub&) = delete;
    FakeGitHub& operator=(const FakeGitHub&) = delete;

    bool start();
    Url baseUrl() const;    // http://127.0.0.1:port
    Url altBaseUrl() const; // http://localhost:port  (different origin, same server)

    std::int64_t addAsset(const std::string& owner, const std::string& repo, const std::string& tag,
                          const std::string& name, const std::string& data);
    // In place of what has that name, with another id, as after deleting it and uploading it again.
    void replaceAsset(const std::string& owner, const std::string& repo, const std::string& tag,
                      const std::string& name, const std::string& data);
    void addRelease(const std::string& owner, const std::string& repo, const std::string& tag, bool prerelease = false);
    void setFile(const std::string& owner, const std::string& repo, const std::string& path, const std::string& data);
    std::string assetData(std::int64_t id) const;

    std::atomic<int> failNext{ 0 };               // next N requests (any path) answer 500
    std::atomic<std::int64_t> dropDlAfter{ -1 };  // next /dl response closes the connection after N body bytes
    std::atomic<int> dropDlTimes{ 1 };            // how many /dl responses the drop applies to
    std::atomic<std::int64_t> stallDlAfter{ -1 }; // next /dl response sends N body bytes then goes silent (one-shot)
    std::atomic<std::int64_t> throttleBytesPerSec{ 0 }; // /dl body pacing
    std::atomic<bool> honorRange{ true };
    std::string corruptDlAt; // non-empty: flip the byte at this offset in /dl bodies (one-shot)
    std::atomic<int> pageSize{ 30 };
    // Raw answers by path, written to the socket as given (status line, headers, body), for redirect and framing tests.
    std::unordered_map<std::string, std::string> rawResponses;
    std::atomic<int> rateLimitRemaining{ 5000 };
    std::string requiredToken; // non-empty: write endpoints demand "Authorization: Bearer <token>" (else 401)
    // Reads of it need requiredToken, as long as it is in here: 404 without one, 401 with a wrong one.
    void setPrivate(const std::string& ownerAndRepo, bool on);
    std::string fileData(const std::string& owner, const std::string& repo, const std::string& path) const;
    std::vector<std::string> assetNames(const std::string& owner, const std::string& repo,
                                        const std::string& tag) const;

    std::vector<Recorded> requests() const; // a copy: the server may be recording more
    std::vector<Recorded> requestsMatching(std::string_view prefix) const;

private:
    using Conn = std::shared_ptr<TestHttpServer::Connection>;
    using Headers = std::vector<std::pair<std::string, std::string>>;

    struct Asset
    {
        std::int64_t id;
        std::string owner;
        std::string repo;
        std::string tag;
        std::string name;
        std::string data;
    };

    struct Rel
    {
        std::int64_t id;
        std::string owner;
        std::string repo;
        std::string tag;
        bool prerelease;
        std::vector<std::int64_t> assets;
    };

    static std::int64_t number(const std::string& s);

    void handle(const Conn& c, const TestHttpServer::Request& r);
    bool route(const Conn& c, const Recorded& req, const std::string& path, const std::string& query);
    bool repoRoute(const Conn& c, const Recorded& req, const std::string& owner, const std::string& repo,
                   const std::string& rest, const std::string& path, const std::string& query);
    void upload(const Conn& c, const Recorded& req, const std::string& owner, const std::string& repo, std::int64_t id,
                const std::string& query);
    void createRelease(const Conn& c, const Recorded& req, const std::string& owner, const std::string& repo);
    void putContents(const Conn& c, const Recorded& req, const std::string& key);
    void listReleases(const Conn& c, const Recorded& req, const std::string& owner, const std::string& repo,
                      const std::string& path, const std::string& query);
    void getContents(const Conn& c, const Recorded& req, const std::string& key);
    void serveDl(const Conn& c, const Recorded& req, std::int64_t id);
    void paced(const Conn& c, std::shared_ptr<const std::string> body, std::size_t offset, std::size_t limit,
               std::size_t slice);

    static void reply(const Conn& c, int status, std::string_view body, Headers headers = {});
    void replyJson(const Conn& c, const Recorded& req, const std::string& json, Headers extra = {});
    std::string releaseJson(const Rel& r) const;
    Headers rateHeaders() const;
    std::int64_t addAssetLocked(const std::string& owner, const std::string& repo, const std::string& tag,
                                const std::string& name, const std::string& data);
    void addReleaseLocked(const std::string& owner, const std::string& repo, const std::string& tag, bool prerelease);
    static std::string sha40(std::string_view data);
    static std::string queryValue(const std::string& query, std::string_view name);

    std::unique_ptr<TestHttpServer> m_server;
    mutable std::mutex m_requestsMutex;
    std::vector<Recorded> m_requests;
    std::vector<Rel> m_releases; // newest first
    std::map<std::int64_t, Asset> m_assets;
    std::unordered_map<std::string, std::string> m_files;
    std::set<std::string> m_private;
    bool mayRead(const Conn& c, const Recorded& req, const std::string& ownerAndRepo) const; // else it answered
    std::int64_t m_nextId = 1000;
};

} // namespace updraft::test
