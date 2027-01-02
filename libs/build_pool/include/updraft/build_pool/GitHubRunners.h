// +--------------------------------------------------------------------------------------------------+
// | File:        GitHubRunners.h                                                                     |
// | Description: GitHub's runners of an organization, asked for as its GitHub App.                   |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2027-01-02                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/base/Json.h"
#include "updraft/base/Time.h"
#include "updraft/build_pool/Export.h"
#include "updraft/build_pool/GitHubApp.h"
#include "updraft/build_pool/RunnerSource.h"

#include <functional>
#include <map>
#include <optional>
#include <string>

namespace updraft::build_pool
{

// GitHub's runners of an organization, asked for as its GitHub App. Used by one thread, which waits for each answer.
class UPDRAFT_BUILD_POOL_EXPORT GitHubRunners : public RunnerSource
{
public:
    struct Answer
    {
        int status = 0; // 0 = none came
        std::string body;
        std::string error;
    };

    // `path` begins after https://api.github.com; `bearer` is the secret it is asked with.
    using Send = std::function<Answer(const std::string& method, const std::string& path, const std::string& bearer,
                                      const std::string& body)>;

    struct Group
    {
        std::int64_t id = 0;
        bool openToPublic = false; // public repositories may use it: then strangers' pull requests can run in it
    };

    GitHubRunners(GitHubApp app, Send send, std::function<base::TimePoint()> now)
        : m_app(std::move(app)),
          m_send(std::move(send)),
          m_now(std::move(now))
    {}

    static Send overHttps();

    Registration join(const std::string& name, const PoolSettings& pool) override;
    State state(const std::string& name, std::int64_t runner, const std::string& organization) override;
    Outcome remove(const std::string& name, std::int64_t runner, const std::string& organization) override;

    // The group of this name; nullopt and *why, which says what is missing for a person to put right.
    std::optional<Group> group(const std::string& organization, const std::string& name, std::string* why);

    // When GitHub stops giving jobs to the runner's version in the newest template it has seen of this pool's
    // organization; nullopt = not known.
    std::optional<base::TimePoint> endOfVersion(const std::string& organization) override;

    void forgetLooks() { m_looks.clear(); } // the next state() asks again

private:
    struct Reply
    {
        int status = 0;
        base::Json json;
        std::string error;
        bool isLater = false; // not reached, or too much asked

        bool ok() const { return status >= 200 && status < 300; }
    };

    struct Access
    {
        std::string token;
        base::TimePoint until{};
    };

    struct Look // at all runners of an organization, so that many VMs need one request
    {
        std::map<std::string, State> runners;
        base::TimePoint at{};
    };

    static constexpr int kPerPage = 100;
    static constexpr int kPages = 10;

    static std::string saidBy(const base::Json& json);
    static bool isSecret(const std::string& text);
    static bool isVersion(const std::string& text);

    Reply ask(const std::string& method, const std::string& path, const std::string& bearer,
              const std::string& body = {}) const;
    // As the App in the organization; a token that isn't taken any more is replaced once.
    Reply call(const std::string& organization, const std::string& method, const std::string& path,
               const std::string& body = {});
    std::optional<Group> findGroup(const std::string& organization, const std::string& name, Reply* failed);
    bool enter(const std::string& organization, Reply* failed);
    const Look* lookAt(const std::string& organization);
    State fresh(const std::string& name, const std::string& organization); // asks for this one alone
    void note(const std::string& organization, const base::Json& runner);

    GitHubApp m_app;
    Send m_send;
    std::function<base::TimePoint()> m_now;
    std::map<std::string, Access> m_access;        // organization ->
    std::map<std::string, Look> m_looks;           // likewise
    std::map<std::string, std::string> m_versions; // likewise: of the last of our runners that was there
};

} // namespace updraft::build_pool
