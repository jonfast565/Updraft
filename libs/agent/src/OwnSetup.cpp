#include "updraft/agent/OwnSetup.h"

#include "updraft/agent/Enrollment.h"
#include "updraft/agent/HomeUpdates.h"
#include "updraft/agent_config/AgentConfig.h"
#include "updraft/base/AppPaths.h"
#include "updraft/base/Fs.h"
#include "updraft/base/Json.h"
#include "updraft/base/TrustedPath.h"
#include "updraft/certs/Certificate.h"
#include "updraft/model/Catalog.h"
#include "updraft/model/Policy.h"
#include "updraft/model/TrustFile.h"

#include <array>

namespace updraft::agent
{

using base::Fs;
using base::Json;

namespace
{

constexpr const char* kPolicy = "channels.json"; // AgentConfig::policyPath, which HomeFleet leaves as it is
constexpr std::size_t kMaxConfig = 1 << 20;

} // namespace

OwnSetup::OwnSetup(Place place, io::HttpClient& http)
    : m_place(std::move(place)),
      m_http(http)
{}

OwnSetup::Place OwnSetup::usual(Scope scope)
{
    return Place
    {
        HomeFleet::builtIn(),
        base::AppPaths::configFile(scope),
        base::AppPaths::stateDir(scope),
        scope,
        {}
    };
}

// What the installers put there before there was anything to go by
bool OwnSetup::isSample(const std::string& text)
{
    const auto json = Json::parse(text);

    return json && (*json)["policy_repo"].asString() == "YOUR-ORG/updraft-policy";
}

std::string OwnSetup::whyNot() const
{
    if (!m_place.home.there())
    {
        return kNoSource;
    }

    if (Fs::existsAny(m_place.config))
    {
        const auto text = Fs::readFile(m_place.config, kMaxConfig);
        std::string why;

        return !text ? kUnreadable : AgentConfig::fromJson(*text, &why) ? kSetUp : isSample(*text) ? "" : kBroken;
    }

    std::string why;

    return Fs::existsAny(m_place.stateDir) && !base::TrustedPath::isTrusted(m_place.stateDir, &why) ? kFolder : "";
}

void OwnSetup::look(std::function<void(bool open)> then)
{
    GitHubConfig github = m_place.github;

    github.token.clear();
    m_github = std::make_unique<GitHubClient>(github, m_http);

    const auto answered = [then = std::move(then)](const base::Result<FetchedFile>& file)
    {
        then(file.ok());
    };

    const HomeFleet::Place& home = m_place.home.place();

    m_github->fetchFile(RepoRef::parse(home.repository), TrustFile::beside(kPolicy), home.branch, {}, answered);
}

void OwnSetup::check(const std::string& token, base::TimePoint now, std::function<void(const std::string&)> then)
{
    if (const std::string why = whyNot(); !why.empty())
    {
        then(why);
        return;
    }

    m_token = token;
    m_files.clear();
    m_config.clear();

    GitHubConfig github = m_place.github;
    github.token = token;

    m_github = std::make_unique<GitHubClient>(github, m_http);
    fetch(0, now, std::move(then));
}

// One after the other: when the first is refused, the rest needn't be asked for.
void OwnSetup::fetch(std::size_t index, base::TimePoint now, std::function<void(const std::string&)> then)
{
    const std::array<std::string, 3> documents{ TrustFile::beside(kPolicy), kPolicy, Catalog::beside(kPolicy) };

    if (index == 2 * documents.size())
    {
        const std::string why = problem(now);

        if (why.empty())
        {
            m_config = m_place.home.config(m_place.scope == Scope::User, m_token).dump(2) + "\n";
        }

        then(why);
        return;
    }

    const std::string name = documents[index / 2] + (index % 2 == 0 ? "" : ".sig");

    auto fetched = [this, index, now, name, then = std::move(then)](const base::Result<FetchedFile>& file)
    {
        if (!file.ok())
        {
            then(said(file.error()));
            return;
        }

        m_files[name] = file->bytes;
        fetch(index + 1, now, then);
    };

    const HomeFleet::Place& home = m_place.home.place();

    m_github->fetchFile(RepoRef::parse(home.repository), name, home.branch, {}, std::move(fetched));
}

std::string OwnSetup::said(const base::Error& e) const
{
    return !HomeUpdates::refusedToken(e) ? e.message
           : m_token.empty()             ? "Updraft's repository is private: a token is needed"
                                         : "GitHub does not accept this token for Updraft's repository";
}

// The same as the agent will ask of them (AgentEngine): a computer that couldn't use them isn't set up for them.
std::string OwnSetup::problem(base::TimePoint now) const
{
    std::string why;
    const auto config = AgentConfig::fromJson(m_place.home.config(m_place.scope == Scope::User, {}).dump(), &why);
    const auto root = config ? certs::Certificate::parse(config->rootCertificate, &why) : std::nullopt;

    if (!root)
    {
        return why;
    }

    Trust trust = certs::Certificate::trustIn(*root);

    const std::string file = TrustFile::beside(kPolicy);
    if (trust.take(m_files.at(file), m_files.at(file + ".sig"), &why) != Trust::Taken::Changed)
    {
        return "the trust file is refused: " + why;
    }

    const std::string machine = Enrollment::machineOf(*config);
    const std::string& policy = m_files.at(kPolicy);

    why = trust.verifyPolicy(policy, m_files.at(std::string(kPolicy) + ".sig"), machine, now);

    const auto parsed = why.empty() ? Policy::fromJson(policy, &why) : std::nullopt;

    if (!parsed)
    {
        return "the policy is refused: " + why;
    }

    if (why = parsed->refusal(0, now); !why.empty())
    {
        return why;
    }

    const std::string list = Catalog::beside(kPolicy);

    why = trust.verify(DocumentKind::Catalog, Right::kSoftware, m_files.at(list), m_files.at(list + ".sig"), machine,
                       now);
    return why.empty() ? why : "the catalogue is refused: " + why;
}

std::string OwnSetup::begin()
{
    if (m_config.empty())
    {
        return "nothing was checked yet";
    }

    if (const std::string why = whyNot(); !why.empty())
    {
        return why; // somebody was quicker
    }

    std::string why;

    if (!base::TrustedPath::makePrivateDir(m_place.stateDir, 0700, &why) ||
        !Fs::makeDirs(Fs::utf8(Fs::path(m_place.config).parent_path()), &why))
    {
        return why;
    }

    m_before = Fs::existsAny(m_place.config) ? Fs::readFile(m_place.config, kMaxConfig) : std::nullopt;
    m_begun = Fs::writeFileAtomic(m_place.config, m_config, Fs::Access::Private, &why);
    return m_begun ? std::string() : why;
}

void OwnSetup::undo()
{
    if (!m_begun)
    {
        return;
    }

    m_begun = false;

    if (m_before)
    {
        Fs::writeFileAtomic(m_place.config, *m_before, Fs::Access::Private);
    }
    else
    {
        Fs::remove(m_place.config);
    }
}

} // namespace updraft::agent
