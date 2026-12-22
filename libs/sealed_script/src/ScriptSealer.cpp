#include "updraft/sealed_script/ScriptSealer.h"

#include "updraft/base/Crypto.h"
#include "updraft/base/Text.h"
#include "updraft/sealed/SecretBox.h"

#include <algorithm>

namespace updraft::sealed_script {

using base::Crypto;
using base::Json;
using fleet::Script;
using fleet::SealedScript;
using sealed::SealedBox;
using sealed::SecretBox;

namespace {

bool has(const std::vector<std::string> &list, const std::string &x) { return std::find(list.begin(), list.end(), x) != list.end(); }

bool targeted(const fleet::CommandTarget &t, const Json &m)
{
    if (t.all || has(t.machines, m["id"].asString())) return true;
    const auto &groups = m["host_groups"].array();
    return std::any_of(groups.begin(), groups.end(), [&](const Json &g) { return has(t.groups, g.asString()); });
}

std::string nameOf(const Json &m)
{
    for (const char *key : {"label", "hostname"}) if (!m[key].asString().empty()) return m[key].asString();
    return m["id"].asString().substr(0, 12);
}

bool refuse(std::string *why, const std::string &message) { if (why) *why = message; return false; }

} // namespace

// ---- who -------------------------------------------------------------------------------------------------------------

Recipients Recipients::of(const Json &machines, const fleet::CommandTarget &target, const KnownMachines &known)
{
    Recipients out;
    std::vector<std::string> missing = target.machines;
    for (const Json &m : machines.array()) {
        if (!targeted(target, m)) continue;
        const std::string &id = m["id"].asString();
        std::erase(missing, id);
        const auto card = MachineCard::read(m["key"], id);
        if (!card) {
            out.lost = out.lost || !known.identity(id).empty();
            out.without.push_back(nameOf(m));
            continue;
        }
        const auto standing = known.standing(id, card->identity);
        (standing == KnownMachines::Standing::Changed ? out.changed : out.ready).push_back({id, nameOf(m), *card});
        if (standing == KnownMachines::Standing::First) out.first.push_back(nameOf(m));
    }
    for (const std::string &id : missing) {   // the server does not list it
        out.lost = out.lost || !known.identity(id).empty();
        out.without.push_back(id.substr(0, 12));
    }
    out.lost = out.lost || !out.changed.empty();
    return out;
}

std::string Recipients::someOf(const std::vector<std::string> &names)
{
    const std::vector<std::string> shown(names.begin(), names.begin() + std::ptrdiff_t(std::min<std::size_t>(names.size(), 5)));
    return base::Text::join(shown, ", ") + (names.size() > shown.size() ? " and " + std::to_string(names.size() - shown.size()) + " more" : std::string());
}

std::string Recipients::problem() const
{
    std::vector<std::string> other;
    for (const Machine &m : changed) other.push_back(m.name);
    if (!other.empty()) return "The key has changed: " + someOf(other) + ". Expected only if the machine was installed again.";
    if (!without.empty()) return "No key for encryption: " + someOf(without) + ".";
    if (ready.empty()) return "No machine to encrypt it to.";
    if (ready.size() > SealedScript::kMaxMachines) return "An encrypted script can go to at most " + std::to_string(SealedScript::kMaxMachines) + " machines at once.";
    return {};
}

std::map<std::string, std::string> Recipients::identities() const
{
    std::map<std::string, std::string> out;
    for (const Machine &m : ready) out[m.id] = m.card.identity;
    return out;
}

// ---- sealing ---------------------------------------------------------------------------------------------------------

// Ties the text to one command and one signer: put into another command it does not open.
std::string ScriptSealer::about(const std::string &command, const std::string &sealTo) { return "updraft sealed script v1\n" + command + "\n" + sealTo; }

fleet::BuiltCommand ScriptSealer::seal(fleet::Command c, const Recipients &to, std::string_view signingKey)
{
    const auto fail = [](std::string why) { return fleet::BuiltCommand{std::nullopt, std::move(why)}; };
    if (c.action != fleet::CommandAction::RunScript) return fail("Only scripts can be encrypted.");
    if (c.cosign) return fail("A script that needs two signatures can't be encrypted: the second person could not read it.");
    if (std::string why = to.problem(); !why.empty()) return fail(std::move(why));
    const auto mine = SealedBox::keysFor(signingKey);
    if (!mine) return fail("That key can't be used for encryption.");
    const std::string key = Crypto::randomBytes(SecretBox::kKeyBytes);
    SealedScript s;
    s.sealTo = mine->publicKey;
    s.own = SealedBox::seal(mine->publicKey, key);
    s.data = SecretBox::seal(key, about(c.id, s.sealTo), Script::toJson(c.script).dump());
    if (s.data.size() > SealedScript::kMaxData) return fail("The script with its arguments and checks is too long to encrypt.");
    c.allMachines = false;
    c.hostGroups.clear();
    c.machines.clear();
    for (const Recipients::Machine &m : to.ready) {
        c.machines.push_back(m.id);
        s.keys.push_back(SealedBox::seal(m.card.box, key));
    }
    c.sealedScript = std::move(s);
    std::string why;
    if (!fleet::CommandCodec::decode(fleet::CommandCodec::encode(c), &why)) return fail(why);   // what the machines will read
    return {std::move(c), {}};
}

std::optional<Script> ScriptSealer::unlock(const std::string &command, const SealedScript &s, const std::string &slot, const SealedBox::Keys &mine, std::string *why)
{
    const auto key = SealedBox::open(mine, slot);
    if (!key) { refuse(why, "it is sealed to another key"); return std::nullopt; }
    const auto text = SecretBox::open(*key, about(command, s.sealTo), s.data);
    if (!text) { refuse(why, "it does not belong to this command, or was changed"); return std::nullopt; }
    const auto json = Json::parse(*text);
    Script out;
    if (!json || !Script::read(*json, &out, why)) { if (!json) refuse(why, "it is not a script"); return std::nullopt; }
    return out;
}

std::optional<Script> ScriptSealer::open(const fleet::Command &c, const std::string &machine, const SealedBox::Keys &mine, std::string *why)
{
    const auto at = std::find(c.machines.begin(), c.machines.end(), machine);
    const std::size_t i = std::size_t(at - c.machines.begin());
    if (at == c.machines.end() || i >= c.sealedScript.keys.size()) { refuse(why, "it has no key for this machine"); return std::nullopt; }
    return unlock(c.id, c.sealedScript, c.sealedScript.keys[i], mine, why);
}

std::optional<Script> ScriptSealer::openOwn(const std::string &command, const SealedScript &s, const SealedBox::Keys &mine)
{
    return unlock(command, s, s.own, mine, nullptr);
}

} // namespace updraft::sealed_script
