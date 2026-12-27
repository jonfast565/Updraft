#include "updraft/certs/EnrolledMachine.h"

#include "updraft/base/Crypto.h"
#include "updraft/certs/MachineVouch.h"
#include "updraft/model/EnrolCode.h"
#include "updraft/model/MachineKey.h"

namespace updraft::certs
{

using base::Crypto;
using base::Json;

std::optional<EnrolledMachine> EnrolledMachine::read(const Json& entry, const Trust& trust,
                                                     const std::vector<Certificate>& roots,
                                                     const std::vector<std::string>& mine)
{
    EnrolledMachine m;
    m.machine = entry["machine"].asString();
    m.access = entry["access"].asString();
    m.enrolled = entry["enrolled"].asString();
    m.asked = entry["asked"].asString();
    const auto key = Crypto::fromBase64(entry["key"].asString(), Crypto::kPublicKeyBytes);

    if (!key || !MachineKey::validId(m.machine) || entry["chain"].size() > MachineKey::kMaxChain)
    {
        return std::nullopt;
    }

    m.key = *key;
    std::vector<MachineKey> chain;

    for (const Json& one : entry["chain"].array())
    {
        if (auto k = MachineKey::parse(one.asString(), nullptr))
        {
            chain.push_back(std::move(*k));
        }
    }

    if (const auto vouch = MachineVouch::parse(entry["vouch"].asString(), nullptr);
        vouch && vouch->machine() == m.machine)
    {
        m.note = vouch->problem(trust, roots);

        if (m.note.empty())
        {
            m.by = vouch->by();
            m.name = vouch->name();
            const Account* who = trust.file() ? trust.file()->find(m.by) : nullptr;
            m.byName = who && !who->label.empty() ? who->label : m.by;
            m.keys = MachineKey::since(vouch->key(), m.machine, chain);
            m.standing = m.keys.back() == m.key ? Standing::Vouched : Standing::Broken;

            if (m.standing == Standing::Broken)
            {
                m.keys.clear();
            }

            return m;
        }
    }

    // The check value was made over the first key, which is where the chain begins.
    const std::string& code = entry["code"].asString();
    const std::string& check = entry["check"].asString();
    const bool whole = !chain.empty() && chain.front().machine() == m.machine &&
                       MachineKey::latest(chain.front().key(), m.machine, chain) == m.key;
    const auto matches = [&](const std::string& k)
    {
        const std::string secret = EnrolCode::secretFor(code, k);
        return !secret.empty() && EnrolCode::checks(check, secret, m.machine, chain.front().key());
    };

    if (whole && std::ranges::any_of(mine, matches))
    {
        m.standing = Standing::Fits;
        m.keys = MachineKey::since(chain.front().key(), m.machine, chain);
    }

    return m;
}

} // namespace updraft::certs
