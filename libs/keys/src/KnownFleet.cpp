#include "updraft/keys/KnownFleet.h"

#include "updraft/base/AppPaths.h"
#include "updraft/base/Fs.h"
#include "updraft/base/Json.h"
#include "updraft/model/KeyFingerprint.h"
#include "updraft/model/RootChain.h"

namespace updraft::keys
{

using base::Fs;
using base::Json;
using certs::Certificate;

namespace
{

constexpr std::size_t kMaxFile = 2 * TrustFile::kMaxBytes;

} // namespace

std::unique_ptr<KnownFleet>& KnownFleet::current()
{
    static std::unique_ptr<KnownFleet> fleet = std::make_unique<KnownFleet>(std::string());

    return fleet;
}

KnownFleet::KnownFleet(std::string file)
    : m_file(std::move(file))
{
    load();
}

KnownFleet& KnownFleet::shared()
{
    return *current();
}

void KnownFleet::use(std::unique_ptr<KnownFleet> fleet)
{
    current() = std::move(fleet);
}

std::string KnownFleet::systemFile()
{
    return base::AppPaths::userDataHome() + "/updraft-fleet/fleet.json";
}

void KnownFleet::useSystem()
{
    use(std::make_unique<KnownFleet>(systemFile()));
}

void KnownFleet::load()
{
    if (m_file.empty() || !Fs::existsAny(m_file))
    {
        return;
    }

    std::string why = "it is damaged";
    const auto bytes = Fs::readFile(m_file, kMaxFile, &why);
    const auto parsed = bytes ? Json::parse(*bytes) : std::nullopt;
    auto root = parsed ? Certificate::parseRootText((*parsed)["root_certificate"].asString(), &why) : std::nullopt;

    if (!root)
    {
        m_problem = "The fleet's root certificate can't be read (" + why + "): " + m_file;
        return;
    }

    m_trust = Certificate::trustIn(*root);
    m_trust.restore((*parsed)["trust"].asString());

    if (!m_trust.problem().empty())
    {
        m_problem = m_trust.problem() + ": " + m_file;
        m_trust = {};
        return;
    }

    for (const Json& one : (*parsed)["later_roots"].array())
    {
        if (auto rootText = Certificate::parseRootText(one.asString(), nullptr))
        {
            m_later.push_back(std::move(*rootText));
        }
    }

    m_root = std::move(root);
}

bool KnownFleet::save(const Certificate& root, const std::vector<Certificate>& later, const Trust& trust,
                      std::string* why) const
{
    if (m_file.empty())
    {
        return true;
    }

    Json list = Json::Array{};

    for (const Certificate& c : later)
    {
        list.push(c.text());
    }

    const std::string text =
        Json().set("root_certificate", root.text()).set("later_roots", list).set("trust", trust.toJson()).dump(2) +
        "\n";
    std::string reason;

    if (Fs::makeDirs(Fs::utf8(Fs::path(m_file).parent_path()), &reason) &&
        Fs::writeFileAtomic(m_file, text, Fs::Access::Private, &reason))
    {
        return true;
    }

    if (why)
    {
        *why = "What is known of the fleet can't be saved: " + reason;
    }

    return false;
}

std::string KnownFleet::problem() const
{
    const std::lock_guard lock(m_mutex);

    return m_problem;
}

std::optional<Certificate> KnownFleet::root() const
{
    const std::lock_guard lock(m_mutex);

    return m_root && !m_trust.movedTo().empty() ? Certificate::parse(m_trust.movedTo(), nullptr) : m_root;
}

std::vector<Certificate> KnownFleet::roots() const
{
    const std::lock_guard lock(m_mutex);
    std::vector<Certificate> all = m_later;

    if (m_root)
    {
        all.insert(all.begin(), *m_root);
    }

    return all;
}

bool KnownFleet::setRoot(const Certificate& root, std::string* why)
{
    const std::lock_guard lock(m_mutex);

    if (m_root && (m_root->der() == root.der() || m_trust.movedTo() == root.der()))
    {
        return true;
    }

    Trust fresh = Certificate::trustIn(root);

    if (!save(root, {}, fresh, why))
    {
        return false;
    }

    m_later.clear();
    m_root = root;
    m_trust = std::move(fresh);
    m_problem.clear();
    return true;
}

Trust KnownFleet::trust() const
{
    const std::lock_guard lock(m_mutex);

    return m_trust;
}

std::optional<std::vector<Certificate>> KnownFleet::rootsAfter(std::string_view key, std::string_view roots)
{
    const auto chain = RootChain::parse(roots, nullptr);

    if (!chain)
    {
        return std::nullopt;
    }

    std::vector<Certificate> later;

    // up to the one it moved to, whose signatures were checked just now
    for (const RootChain::Step* step : chain->after(key))
    {
        if (auto certificate = Certificate::parse(step->certificate, nullptr))
        {
            later.push_back(std::move(*certificate));
        }
    }

    return later;
}

Trust::Taken KnownFleet::take(std::string_view json, std::string_view sig, std::string* why, std::string_view roots)
{
    const std::lock_guard lock(m_mutex);

    if (!m_root)
    {
        if (why)
        {
            *why = m_problem.empty() ? "This computer doesn't know the fleet's root certificate." : m_problem;
        }

        return Trust::Taken::Refused;
    }

    Trust fresh = m_trust;
    const auto taken = fresh.take(json, sig, why, roots);

    if (taken != Trust::Taken::Changed)
    {
        return taken;
    }

    std::vector<Certificate> later = m_later;

    if (fresh.movedTo() != m_trust.movedTo())
    {
        if (auto moved = rootsAfter(m_root->key(), roots))
        {
            later = std::move(*moved);
        }
    }

    if (!save(*m_root, later, fresh, why))
    {
        return Trust::Taken::Refused;
    }

    m_later = std::move(later);
    m_trust = std::move(fresh);
    return taken;
}

std::optional<Account> KnownFleet::holder(std::string_view publicKey) const
{
    const std::lock_guard lock(m_mutex);
    const Account* account = m_trust.file() ? m_trust.file()->holder(KeyFingerprint::of(publicKey)) : nullptr;

    return account ? std::optional(*account) : std::nullopt;
}

bool KnownFleet::switchToNewKey(KeyRing& ring, std::string* why) const
{
    why->clear();

    const auto next = ring.next();

    return next && holder(next->publicKey) && ring.activateNext(why);
}

} // namespace updraft::keys
