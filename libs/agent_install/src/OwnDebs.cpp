#include "updraft/agent_install/OwnDebs.h"

#include "updraft/base/Crypto.h"
#include "updraft/base/Json.h"
#include "updraft/base/Sha256.h"
#include "updraft/base/Text.h"

namespace updraft::agent
{

namespace
{

constexpr const char* kOwnDebs = "own.debs"; // version -> SHA-256

}

bool OwnDebs::isHere(const std::string& version, const std::string& file) const
{
    const auto known = base::Json::parse(m_db.setting(kOwnDebs));
    const std::string& sha = known ? (*known)[version].asString() : std::string();

    return !sha.empty() && base::Crypto::toHex(base::Sha256::file(file).value_or("")) == sha;
}

void OwnDebs::note(const std::string& version, const std::string& sha256, const std::string& other) const
{
    const auto known = base::Json::parse(m_db.setting(kOwnDebs));
    base::Json now = base::Json::Object{};

    if (known && !other.empty() && known->contains(other))
    {
        now.set(other, (*known)[other]);
    }

    m_db.setSetting(kOwnDebs, now.set(version, base::Text::lower(sha256)).dump());
}

} // namespace updraft::agent
