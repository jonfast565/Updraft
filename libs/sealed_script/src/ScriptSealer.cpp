#include "updraft/sealed_script/ScriptSealer.h"

#include "updraft/base/Crypto.h"
#include "updraft/fleet/CommandCodec.h"
#include "updraft/fleet/Rights.h"

#include <algorithm>

namespace updraft::sealed_script
{

using base::Crypto;
using base::Json;
using fleet::Script;

fleet::BuiltCommand ScriptSealer::seal(fleet::Command c, const std::vector<Machine>& machines,
                                       const std::vector<std::string>& people, std::string_view mySecret)
{
    const auto fail = [](std::string why)
    {
        return fleet::BuiltCommand
        {
            std::nullopt,
            std::move(why)
        };
    };

    if (c.action != fleet::CommandAction::RunScript)
    {
        return fail("Only scripts can be encrypted.");
    }

    if (mySecret.size() != Crypto::kSecretKeyBytes)
    {
        return fail("That key can't be used for encryption.");
    }

    if (machines.empty())
    {
        return fail("No machine to encrypt it to.");
    }

    if (machines.size() > kMaxMachines)
    {
        return fail("A script can go to at most " + std::to_string(kMaxMachines) + " machines at once.");
    }

    if (people.size() > kMaxPeople)
    {
        return fail("More than " + std::to_string(kMaxPeople) +
                    " people may approve scripts: that is too many to encrypt one for.");
    }

    std::vector<std::string> readers;

    const auto add = [&readers](std::string key)
    {
        if (std::ranges::find(readers, key) == readers.end())
        {
            readers.push_back(std::move(key));
        }
    };

    c.allMachines = false;
    c.hostGroups.clear();
    c.machines.clear();

    for (const Machine& m : machines)
    {
        c.machines.push_back(m.id);
        add(m.key);
    }

    add(std::string(mySecret.substr(Crypto::kSecretKeyBytes - Crypto::kPublicKeyBytes)));

    for (const std::string& p : people)
    {
        add(p);
    }

    c.sealedScript = SealedLetter::seal(readers, fleet::SealedScript::about(c), Script::toJson(c.script).dump(),
                                        Crypto::randomBytes(SealedLetter::kSeedBytes));

    if (c.sealedScript.empty())
    {
        return fail("One of the machines has a damaged key.");
    }

    std::string why;
    if (!fleet::CommandCodec::decode(fleet::CommandCodec::encode(c), &why))
    {
        return fail(why); // what the machines will read
    }

    return { std::move(c), {} };
}

std::optional<Script> ScriptSealer::open(const fleet::Command& c, std::string_view mySecret, std::string* why)
{
    auto openLetter = [mySecret](std::string_view about, std::string_view letter)
    {
        return SealedLetter::open(mySecret, about, letter);
    };

    return fleet::SealedScript::open(c, std::move(openLetter), why);
}

std::vector<std::string> ScriptSealer::approvers(const Trust& trust, base::TimePoint now)
{
    std::vector<std::string> keys;

    if (!trust.file())
    {
        return keys;
    }

    for (const Account& account : trust.file()->accounts)
    {
        // no second signature, so nothing to read
        if (account.kind == Account::Kind::Automation || !fleet::Rights::may(account, fleet::CommandAction::RunScript))
        {
            continue;
        }

        addValidKeys(account, now, &keys);
    }

    return keys;
}

void ScriptSealer::addValidKeys(const Account& account, base::TimePoint now, std::vector<std::string>* keys)
{
    for (const AccountCertificate& certificate : account.certificates)
    {
        if (certificate.valid(now))
        {
            keys->push_back(certificate.key);
        }
    }
}

} // namespace updraft::sealed_script
