#include "updraft/agent/HomeUpdates.h"

#include "updraft/agent_config/AgentConfig.h"

#include "updraft/agent/OwnFile.h"
#include "updraft/base/Crypto.h"
#include "updraft/machine_care/StoredValues.h"
#include "updraft/model/TrustFile.h"

namespace updraft::agent
{

namespace
{

constexpr const char* kServes = "home.serves";
constexpr const char* kLooked = "home.looked";

} // namespace

GitHubConfig HomeUpdates::withoutToken(GitHubConfig config)
{
    config.token.clear();
    return config;
}

HomeUpdates::HomeUpdates(const AgentConfig& config, StateDb& db, io::HttpClient& http)
    : m_config(config),
      m_db(db),
      m_open(std::make_unique<GitHubClient>(withoutToken(config.github), http))
{}

bool HomeUpdates::serves(const AgentConfig& config)
{
    return config.source.kind == "github" &&
           config.home.is(config.policyRepo.toString(), base::Crypto::toBase64(config.rootCertificate));
}

bool HomeUpdates::settle()
{
    const bool now = serves(m_config);

    if (!now && m_db.setting(kServes) == "1" && !forget())
    {
        return false;
    }

    return m_db.setSetting(kServes, now ? "1" : "");
}

// The next fleet begins at its own numbers, and nobody of this one may approve anything there.
bool HomeUpdates::forget()
{
    for (const char* key :
    {
        "trust.file", "trust.seen", "trust.etag", "policy.accepted", "policy.etag", "catalog.file", "catalog.accepted",
        "catalog.etag", "catalog.grants", kLooked
    })
    {
        if (!m_db.setSetting(key, {}))
        {
            return false;
        }
    }

    return m_db.forgetPolicy();
}

bool HomeUpdates::wantsLook(base::TimePoint now, bool refused) const
{
    if (m_config.github.token.empty() || !serves(m_config))
    {
        return false;
    }

    const auto last = StoredValues::time(m_db.setting(kLooked));

    return refused || !last || now < *last || now - *last >= kLookEvery;
}

void HomeUpdates::look(base::TimePoint now, std::function<void(bool open)> then)
{
    m_db.setSetting(kLooked, StoredValues::timeText(now));

    const auto answered = [then = std::move(then)](const base::Result<FetchedFile>& file)
    {
        then(file.ok());
    };

    m_open->fetchFile(m_config.policyRepo, TrustFile::beside(m_config.policyPath), m_config.policyRef, {}, answered);
}

std::string HomeUpdates::dropToken() const
{
    return OwnFile::without(m_config.file, "github_token");
}

bool HomeUpdates::refusedToken(const base::Error& e)
{
    return e.httpStatus == 401 || e.httpStatus == 403 || e.httpStatus == 404;
}

std::string HomeUpdates::said(const base::Error& e) const
{
    if (!serves(m_config) || !refusedToken(e))
    {
        return e.message;
    }

    return m_config.github.token.empty() ? "Updraft's repository is private or can't be reached"
                                         : "GitHub does not accept the token for Updraft's repository";
}

} // namespace updraft::agent
