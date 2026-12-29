// +--------------------------------------------------------------------------------------------------+
// | File:        ReleaseFollower.h                                                                   |
// | Description: Fetches the releases of packages whose grant names a GitHub repository into the     |
// |              update folder.                                                                      |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-29                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "AuditLog.h"
#include "FleetTrust.h"
#include "FollowedReleases.h"
#include "Repository.h"
#include "updraft/base/Json.h"
#include "updraft/base/Result.h"
#include "updraft/base/Time.h"
#include "updraft/github/GitHubClient.h"
#include "updraft/github/Release.h"
#include "updraft/github/ReleaseAsset.h"
#include "updraft/io/EventLoop.h"
#include "updraft/io_curl/CurlHttpClient.h"

#include <chrono>
#include <condition_variable>
#include <cstdint>
#include <functional>
#include <map>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <thread>
#include <utility>
#include <vector>

// Fetches the releases of packages whose grant names a GitHub repository into the update folder. The repository is
// what a person approved in the grant; a release counts only when an account with the right `release` approved it, like
// one that somebody sends (Repository.h). So GitHub is a relay: it can hold a version back and never add one, and
// nothing goes to a machine before a person rolls it out.
//
//   POST /admin/releases/check                 looks now, also at what was refused before
//   GET  /admin/releases/source                -> {"token_set", "api"}
//   PUT  /admin/releases/source {"token"}      "" forgets it; the token itself is never answered
//
// The first time the newest release of a package is taken, afterwards every one published since. It works on a thread
// of its own and holds the server's lock only for single steps: to read what is wanted, and for each piece it hands
// over.
class ReleaseFollower
{
public:
    using Json = updraft::base::Json;
    using TimePoint = updraft::base::TimePoint;
    using Answer = Repository::Answer;

    struct Options
    {
        std::string api = "https://api.github.com"; // only the server's own file says otherwise: the token goes there
        std::chrono::milliseconds every{ std::chrono::minutes(15) };
        std::chrono::milliseconds pause{ 1000 }; // before a piece that did not arrive is asked for again
    };

    // What of the server it works on, all under `lock`.
    struct Around
    {
        std::mutex& lock;
        FleetTrust& trust;
        Repository& repository;
        FollowedReleases& kept;
        AuditLog& audit;
        std::string folder;            // the update folder
        std::function<void()> changed; // it stands differently with one of them; under the lock
    };

    ReleaseFollower(Options o, Around around)
        : m_opt(std::move(o)),
          m_around(std::move(around))
    {}

    ~ReleaseFollower(); // not under the lock
    ReleaseFollower(const ReleaseFollower&) = delete;
    ReleaseFollower& operator=(const ReleaseFollower&) = delete;

    static std::string problem(const Options& o); // "" when the address may be used
    void start();
    void look(); // the catalogue or the trust file may be another one

    // These under the server's lock.
    std::optional<Answer> handle(const std::string& method, const std::string& path, const Json& body,
                                 const std::string& by, TimePoint now);

    void removed(const std::string& product, const std::string& tag) const { m_around.kept.removed(product, tag); }

    Json state(TimePoint now) const; // each followed package, and where it stands

private:
    static constexpr std::int64_t kPiece = std::int64_t(4) << 20;
    static constexpr std::int64_t kMaxManifest = 1 << 20;
    static constexpr std::int64_t kMaxSignature = 64 * 1024;
    static constexpr std::size_t kMaxToken = 500;
    static constexpr int kTries = 3;

    struct Want
    {
        std::string package;
        std::string repo;

        std::string key() const { return package + '\n' + repo; }
    };

    // How the last look at a package went; under the server's lock.
    struct Look
    {
        std::optional<TimePoint> at;
        std::optional<TimePoint> notBefore; // GitHub asked for a pause
        std::string problem;
        bool busy = false;
        std::string coming; // the version that is being fetched
        std::int64_t have = 0;
        std::int64_t size = 0;
    };

    enum class Outcome
    {
        Taken,
        GoOn, // not this one: the next
        Stop  // not now: the problem is noted
    };

    std::vector<Want> wanted(TimePoint now) const; // under the lock
    bool stillWanted(const Want& w, TimePoint now) const;
    std::vector<Want> due(TimePoint now, bool all) const;

    void run();
    void round(bool all);
    void waitForNext();
    bool stopping() const;
    bool asked() const;
    void follow(const Want& w, bool all);
    std::vector<updraft::Release> worthALook(const std::vector<FollowedReleases::Entry>& kept,
                                             std::vector<updraft::Release> all, bool* first) const;
    Outcome consider(const Want& w, const updraft::Release& release, bool again);
    // It is approved, as far as the documents say: brings its files.
    Outcome bring(const Want& w, const updraft::Release& release, FollowedReleases::Entry* entry,
                  const Json& documents);
    Outcome bringFile(const Want& w, const updraft::ReleaseAsset& asset, const std::string& id, std::size_t number,
                      const Json& file, FollowedReleases::Entry* entry);
    updraft::base::Result<std::string> piece(const updraft::ReleaseAsset& asset, std::int64_t from, std::int64_t count);
    Outcome settle(FollowedReleases::Entry* entry, FollowedReleases::State state, const std::string& why = {});
    Outcome trouble(const Want& w, const std::string& what);
    Outcome trouble(const Want& w, const updraft::base::Error& e);
    static std::string said(const updraft::base::Error& e);

    // Runs the loop until `ask` was answered, or the server ends.
    template <typename T>
    updraft::base::Result<T> answerOf(const std::function<void(std::function<void(updraft::base::Result<T>)>)>& ask);
    void pause(std::chrono::milliseconds time);
    void connect(); // with the token as it is now

    Options m_opt;
    Around m_around;
    std::map<std::string, Look> m_looks; // under the server's lock
    std::string m_token;                 // the one m_github has; its thread only
    std::unique_ptr<updraft::io::EventLoop> m_loop;
    std::unique_ptr<updraft::io::CurlHttpClient> m_http;
    std::unique_ptr<updraft::GitHubClient> m_github;

    mutable std::mutex m_wakeLock; // the three below
    std::condition_variable m_wake;
    bool m_stop = false;
    bool m_poked = false;
    bool m_all = false; // somebody asked: whatever was looked at lately, and what was refused
    std::thread m_thread;
};
