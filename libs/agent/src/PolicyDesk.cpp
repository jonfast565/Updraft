#include "updraft/agent/PolicyDesk.h"

#include "updraft/agent/Catalogue.h"
#include "updraft/agent/HomeUpdates.h"
#include "updraft/agent/PolicyHost.h"
#include "updraft/agent/TrustKeeper.h"
#include "updraft/agent_config/AgentConfig.h"
#include "updraft/base/Crypto.h"
#include "updraft/base/Error.h"
#include "updraft/base/Time.h"
#include "updraft/github/GitHubClient.h"
#include "updraft/model/Catalog.h"
#include "updraft/model/Right.h"
#include "updraft/model/RootChain.h"
#include "updraft/model/TrustFile.h"
#include "updraft/state/StateDb.h"

#include <utility>

namespace updraft::agent
{

PolicyDesk::PolicyDesk(const Around& around, PolicyHost& host)
    : m_config(around.config),
      m_db(around.db),
      m_trust(around.trust),
      m_catalogue(around.catalogue),
      m_source(around.source),
      m_home(around.home),
      m_client(around.client),
      m_host(host),
      m_serials(Right::kPolicy)
{}

bool PolicyDesk::restore()
{
    return m_serials.restore(m_db.readSetting("policy.accepted").value_or("unreadable"));
}

// The trust file comes first, then the catalogue, then the policy.
void PolicyDesk::check()
{
    m_checking = true;
    m_again = false;
    m_began = std::chrono::steady_clock::now();
    m_nothingYet = false;
    m_problem.clear();
    m_host.event("checkStarted", base::Json::Object{});

    const auto then = [this]
    {
        const auto thenFetchPolicy = [this]
        {
            fetchPolicy();
        };

        fetchCatalogue(thenFetchPolicy);
    };

    if (!m_home.wantsLook(m_host.now(), false))
    {
        return fetchTrust(then);
    }

    const auto looked = [this, then](bool)
    {
        fetchTrust(then);
    };

    lookWithoutToken(looked);
}

void PolicyDesk::lookWithoutToken(std::function<void(bool open)> then)
{
    const auto looked = [this, then = std::move(then)](bool open)
    {
        if (open)
        {
            m_config.github.token.clear();
            m_client.dropToken();

            const std::string why = m_home.dropToken();

            m_host.record(why.empty() ? "info" : "warn",
                          why.empty()
                              ? "Updraft's repository is public: the token for it is gone from the settings"
                              : "Updraft's repository is public, but its token is still in the settings: " + why);
        }

        then(open);
    };

    m_home.look(m_host.now(), looked);
}

// Before the policy, and on its own: a policy that did not change says nothing about who may sign the next one. Goes on
// whatever comes of it: without a trust file nothing is accepted, and with an older one the machine works on.
void PolicyDesk::fetchTrust(std::function<void()> then)
{
    const std::string path = TrustFile::beside(m_config.policyPath);

    auto callback = [this, path, then = std::move(then)](base::Result<FetchedFile> f)
    {
        if (!f && HomeUpdates::refusedToken(f.error()) && m_home.wantsLook(m_host.now(), true))
        {
            const auto looked = [this, then](bool open)
            {
                open ? fetchTrust(then) : then();
            };

            return lookWithoutToken(looked);
        }

        if (!f)
        {
            m_host.log("warn", "no trust file from the update source: " + m_home.said(f.error()));
        }

        if (!f || f->notModified)
        {
            return then();
        }

        auto onTrustSignature = [this, file = *f, then](base::Result<FetchedFile> sig)
        {
            if (sig)
            {
                return takeTrust(file, sig->bytes, then);
            }

            m_host.log("warn", "no signature of the trust file: " + sig.error().message);
            then();
        };

        m_source.fetchPolicyFile(path + ".sig", {}, std::move(onTrustSignature));
    };

    m_source.fetchPolicyFile(path, m_trust.etag(), std::move(callback));
}

// roots.json is only asked for when the trust file is of a root this machine does not know.
void PolicyDesk::takeTrust(const FetchedFile& file, const std::string& sig, std::function<void()> then)
{
    const auto taken = [this, file, sig, then](const std::string& roots)
    {
        if (m_trust.take(file.bytes, sig, roots) && m_trust.report()["problem"].isNull())
        {
            m_trust.setEtag(file.etag);
        }

        m_host.trustTaken();
        then();
    };

    if (m_trust.trust().rootSigned(file.bytes, sig))
    {
        return taken({});
    }

    auto callback = [taken](base::Result<FetchedFile> roots)
    {
        taken(roots ? roots->bytes : std::string());
    };

    m_source.fetchPolicyFile(RootChain::beside(m_config.policyPath), {}, std::move(callback));
}

// Most fleets have none at first: that one is missing is nothing to report.
void PolicyDesk::fetchCatalogue(std::function<void()> then)
{
    const std::string path = Catalog::beside(m_config.policyPath);

    auto callback = [this, path, then = std::move(then)](base::Result<FetchedFile> f)
    {
        if (!f && f.error().kind != base::Error::Kind::NotFound)
        {
            m_host.log("warn", "no catalogue from the update source: " + f.error().message);
        }

        if (!f || f->notModified)
        {
            return then();
        }

        auto onCatalogueSignature = [this, file = *f, then](base::Result<FetchedFile> sig)
        {
            const std::string why = sig ? m_catalogue.take(file.bytes, sig->bytes, file.etag, m_host.now())
                                        : "no signature of the catalogue: " + sig.error().message;
            if (!why.empty())
            {
                m_host.log("warn", why);
            }
            else
            {
                m_host.catalogueTaken();
            }

            then();
        };

        m_source.fetchPolicyFile(path + ".sig", {}, std::move(onCatalogueSignature));
    };

    m_source.fetchPolicyFile(path, m_catalogue.etag(), std::move(callback));
}

void PolicyDesk::fetchPolicy()
{
    const std::string etag = stored() ? m_db.setting("policy.etag") : std::string();

    const auto callback = [this](base::Result<FetchedFile> doc)
    {
        onPolicyFetched(std::move(doc));
    };

    m_source.fetchPolicyFile(m_config.policyPath, etag, callback);
}

void PolicyDesk::finishCheck()
{
    if (std::exchange(m_again, false))
    {
        m_host.checkAgain();
    }

    m_host.checkEnding();
    m_checking = false;
    m_last = base::Time::now();
    m_host.checkEnded();
}

void PolicyDesk::failCheck(const std::string& level, const std::string& message)
{
    m_problem = message;
    m_host.log(level, message);
    finishCheck();
}

// The last one accepted, as long as whoever signed it may still sign one.
std::optional<Policy> PolicyDesk::stored() const
{
    if (!m_serials.lastCounts(m_trust.trust(), m_host.machineHash()))
    {
        return std::nullopt;
    }

    const std::string text =
        m_db.currentPolicyJson(); // another one than was accepted last: stopped before it was stored

    return m_serials.isLast(base::Crypto::sha256Hex(text)) ? Policy::fromJson(text) : std::nullopt;
}

void PolicyDesk::useStoredPolicy()
{
    if (const auto lastGood = stored())
    {
        if (const std::string why = lastGood->refusal(m_config.minPolicySerial, m_host.now()); !why.empty())
        {
            failCheck("error", why);
            return;
        }

        m_host.apply(*lastGood);
    }

    finishCheck();
}

// The fleet's own server says that it has no policy, and this machine never had one: a new fleet, not a fault. One that
// was there and is gone is a fault, and so is an address elsewhere, which may be mistyped.
bool PolicyDesk::awaitsFirstPolicy(const base::Error& e) const
{
    return e.kind == base::Error::Kind::NotFound && !m_db.currentPolicySerial() && fleetHasUpdates();
}

bool PolicyDesk::fleetHasUpdates() const
{
    const std::string& report = m_config.report.url;

    return report.ends_with("/v1/report") &&
           m_config.source.url.starts_with(report.substr(0, report.rfind("/v1/report") + 1));
}

void PolicyDesk::onPolicyFetched(base::Result<FetchedFile> doc)
{
    if (!doc.ok() && awaitsFirstPolicy(doc.error()))
    {
        m_nothingYet = true;
        finishCheck();
        return;
    }

    if (!doc.ok())
    {
        m_problem = m_home.said(doc.error());
        m_host.log("warn", "policy check failed: " + m_problem);
        finishCheck();
        return;
    }

    if (doc->notModified)
    {
        useStoredPolicy();
        return;
    }

    std::string bytes = std::move(doc->bytes);
    std::string etag = std::move(doc->etag);

    auto callback = [this, bytes, etag](base::Result<FetchedFile> sig)
    {
        if (!sig.ok())
        {
            failCheck("error", "policy signature unavailable: " + sig.error().message);
            return;
        }

        acceptPolicy(bytes, sig->bytes, etag);
    };

    m_source.fetchPolicyFile(m_config.policyPath + ".sig", {}, std::move(callback));
}

// The signature is checked over the raw bytes before they are parsed; a policy that fails never replaces the last good
// one.
void PolicyDesk::acceptPolicy(const std::string& bytes, const std::string& sig, const std::string& etag)
{
    std::string signer;

    const std::string bad = m_trust.trust().verifyPolicy(bytes, sig, m_host.machineHash(), m_host.now(), &signer);
    if (!bad.empty())
    {
        failCheck("error", "policy refused: " + bad);
        return;
    }

    std::string perr;
    const auto policy = Policy::fromJson(bytes, &perr);

    if (!policy)
    {
        failCheck("error", "policy is invalid: " + perr);
        return;
    }

    if (const std::string why = policy->refusal(m_config.minPolicySerial, m_host.now()); !why.empty())
    {
        const auto lastGood = stored();
        if (!lastGood || !lastGood->refusal(m_config.minPolicySerial, m_host.now()).empty())
        {
            failCheck("error", why);
            return;
        }

        m_problem = why;
        m_host.log("error", why);
        useStoredPolicy();
        return;
    }

    storeAndApply(*policy, bytes, etag, signer);
}

void PolicyDesk::storeAndApply(const Policy& policy, const std::string& bytes, const std::string& etag,
                               const std::string& signer)
{
    const std::string name = "Policy " + std::to_string(policy.serial);

    const auto save = [this](std::string* why)
    {
        const bool saved = m_db.setSetting("policy.accepted", m_serials.toJson());

        if (!saved)
        {
            *why = m_db.lastError();
        }

        return saved;
    };

    if (const std::string why = m_serials.admit({ name, policy.serial, base::Crypto::sha256Hex(bytes), signer },
                                                m_trust.trust(), m_host.machineHash(), save);
        !why.empty())
    {
        m_problem = why;
        m_host.log("error", why);
        return useStoredPolicy();
    }

    // the serial is known first: stopped in between, the same policy is stored at the next check
    const bool changed = m_db.currentPolicyJson() != bytes;

    if (changed && !m_db.storePolicy(policy.serial, bytes, etag))
    {
        m_problem = "cannot store the policy: " + m_db.lastError();
        finishCheck();
        return;
    }

    m_db.setSetting("policy.etag", etag);

    if (changed)
    {
        m_host.log("info", name + " accepted, approved by " + signer);
        m_host.event("policyUpdated", base::Json().set("serial", double(policy.serial)));
    }

    m_host.apply(policy);
    finishCheck();
}

} // namespace updraft::agent
