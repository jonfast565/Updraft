#include "updraft/certs/EnrolledMachine.h"

#include "updraft/base/Crypto.h"
#include "updraft/certs/MachineVouch.h"
#include "updraft/model/EnrollCode.h"
#include "updraft/model/MachineKey.h"

#include <algorithm>

namespace updraft::certs
{

using base::Crypto;
using base::Json;

std::optional<EnrolledMachine> EnrolledMachine::read(const Json& entry, const Trust& trust,
                                                     const std::vector<Certificate>& roots,
                                                     const std::vector<std::string>& mine)
{
    EnrolledMachine machine;
    machine.machine = entry["machine"].asString();
    machine.access = entry["access"].asString();
    machine.enrolled = entry["enrolled"].asString();
    machine.asked = entry["asked"].asString();
    const auto key = Crypto::fromBase64(entry["key"].asString(), Crypto::kPublicKeyBytes);

    if (!key || !MachineKey::validId(machine.machine) || entry["chain"].size() > MachineKey::kMaxChain)
    {
        return std::nullopt;
    }

    machine.key = *key;

    std::vector<MachineKey> chain;

    for (const Json& one : entry["chain"].array())
    {
        if (auto parsedKey = MachineKey::parse(one.asString(), nullptr))
        {
            chain.push_back(std::move(*parsedKey));
        }
    }

    if (const auto vouch = MachineVouch::parse(entry["vouch"].asString(), nullptr);
        vouch && vouch->machine() == machine.machine)
    {
        machine.note = vouch->problem(trust, roots);

        if (machine.note.empty())
        {
            machine.by = vouch->by();
            machine.name = vouch->name();

            const Account* who = trust.file() ? trust.file()->find(machine.by) : nullptr;

            machine.byName = who && !who->label.empty() ? who->label : machine.by;
            machine.keys = MachineKey::since(vouch->key(), machine.machine, chain);
            machine.standing = machine.keys.back() == machine.key ? Standing::Vouched : Standing::Broken;

            if (machine.standing == Standing::Broken)
            {
                machine.keys.clear();
            }

            return machine;
        }
    }

    // The check value was made over the first key, which is where the chain begins.
    const std::string& code = entry["code"].asString();
    const std::string& check = entry["check"].asString();
    const bool whole = !chain.empty() && chain.front().machine() == machine.machine &&
                       MachineKey::latest(chain.front().key(), machine.machine, chain) == machine.key;

    const auto matches = [&](const std::string& k)
    {
        const std::string secret = EnrollCode::secretFor(code, k);

        return !secret.empty() && EnrollCode::checks(check, secret, machine.machine, chain.front().key());
    };

    if (whole && std::ranges::any_of(mine, matches))
    {
        machine.standing = Standing::Fits;
        machine.keys = MachineKey::since(chain.front().key(), machine.machine, chain);
    }

    return machine;
}

} // namespace updraft::certs
