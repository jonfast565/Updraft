#include "updraft/fleet/CommandReview.h"

#include "updraft/base/Crypto.h"
#include "updraft/base/Text.h"

#include <algorithm>
#include <functional>

namespace updraft::fleet {

using base::Crypto;
using base::Json;
using base::Text;

namespace {

bool reject(std::string *why, const std::string &message)
{
    if (why) *why = message;
    return false;
}

// Every value inside a payload with the path to it ("script.checks[0].name").
class Leaves {
public:
    using Visit = std::function<void(const std::string &path, const Json &value)>;
    static void walk(const Json &v, const std::string &path, const Visit &visit)
    {
        if (v.isObject() && v.size() > 0) {
            for (const auto &[key, member] : v.object()) walk(member, path.empty() ? key : path + "." + key, visit);
            return;
        }
        if (v.isArray() && v.size() > 0) {
            for (std::size_t i = 0; i < v.size(); ++i) walk(v[i], path + "[" + std::to_string(i) + "]", visit);
            return;
        }
        visit(path, v);
    }
    static bool isLong(const std::string &path, const Json &v)
    {
        return v.isString() && (path == "script.body" || v.asString().size() > 120 || Text::contains(v.asString(), "\n"));
    }
};

// Shown on their own lines, in words.
bool isHeader(const std::string &path)
{
    static const std::vector<std::string> names = {"v", "id", "serial", "issued", "expires", "action", "all"};
    return std::find(names.begin(), names.end(), path) != names.end() || path.starts_with("machines[") || path.starts_with("host_groups[");
}

} // namespace

std::optional<CommandReview> CommandReview::open(std::string_view envelope, const CommandKeys &keys, std::string *why)
{
    const auto env = CommandEnvelope::parse(envelope);
    if (!env || !env->cosigned || env->signatures.size() != 1) { reject(why, "not a command waiting for a second signature"); return std::nullopt; }
    const auto c = CommandCodec::decode(env->payload, why);
    if (!c) return std::nullopt;
    if (!c->cosign) { reject(why, "the command is not made for two signatures"); return std::nullopt; }
    CommandReview r;
    r.m_payload = env->payload;
    r.m_json = Json::parse(env->payload).value_or(Json());
    r.m_command = *c;
    r.m_keys = keys;
    const CommandSignature &sig = env->signatures.front();
    r.m_signer = keys.signer(sig.key);
    const CommandKey *k = keys.find(sig.key);
    r.m_first = !k ? First::UnknownKey : Crypto::verify(env->payload, sig.signature, k->publicKey) ? First::Verified : First::BadSignature;
    return r;
}

std::vector<CommandReview> CommandReview::openAll(const Json &answer, const CommandKeys &keys, int *unreadable)
{
    std::vector<CommandReview> out;
    if (unreadable) *unreadable = 0;
    for (const Json &e : answer["pending"].array()) {
        auto r = open(e["envelope"].dump(), keys, nullptr);
        if (r) out.push_back(std::move(*r));
        else if (unreadable) ++*unreadable;
    }
    std::sort(out.begin(), out.end(), [](const CommandReview &a, const CommandReview &b) { return a.m_command.serial < b.m_command.serial; });
    return out;
}

std::string CommandReview::firstText() const
{
    const std::string shortKey = KeyFingerprint::shortForm(m_signer.fingerprint);
    switch (m_first) {
    case First::Verified: return m_signer.name();
    case First::UnknownKey: return "unknown key " + shortKey;
    case First::BadSignature: break;
    }
    return "bad signature (it claims " + m_signer.name() + ")";
}

std::string CommandReview::targetsText(const Command &c)
{
    std::vector<std::string> parts;
    if (c.allMachines) parts.push_back("Every machine");
    if (!c.hostGroups.empty()) parts.push_back((c.hostGroups.size() == 1 ? "Group " : "Groups ") + Text::join(c.hostGroups, ", "));
    if (!c.machines.empty()) parts.push_back((c.machines.size() == 1 ? "Machine " : "Machines ") + Text::join(c.machines, ", "));
    return Text::join(parts, "; ");
}

std::vector<CommandReview::Fact> CommandReview::facts() const
{
    const Command &c = m_command;
    std::vector<Fact> out{{"Action", CommandCodec::actionName(c.action)}, {"Targets", targetsText(c)}, {"Valid until", base::Time::toIso(c.expires)}};
    Leaves::walk(m_json, {}, [&](const std::string &path, const Json &v) {
        if (isHeader(path)) return;
        const std::string text = v.isString() ? v.asString() : v.dump();
        out.push_back({SignerLabel::revealed(path), Leaves::isLong(path, v) ? std::to_string(text.size()) + " bytes, shown in full below" : SignerLabel::revealed(text)});
    });
    for (Fact f : {Fact{"First signature", firstText()}, Fact{"Issued", base::Time::toIso(c.issued)}, Fact{"Serial", std::to_string(c.serial)}, Fact{"Command", c.id}})
        out.push_back(std::move(f));
    return out;
}

std::vector<CommandReview::Fact> CommandReview::texts() const
{
    std::vector<Fact> out;
    Leaves::walk(m_json, {}, [&](const std::string &path, const Json &v) {
        if (!isHeader(path) && Leaves::isLong(path, v)) out.push_back({SignerLabel::revealed(path), SignerLabel::revealed(v.asString())});
    });
    return out;
}

std::string CommandReview::problem(base::TimePoint now) const
{
    if (now >= m_command.expires) return "It has expired: push it again.";
    if (m_first == First::BadSignature) return "The first signature is not genuine: decline it.";
    if (m_first == First::UnknownKey) return "It is signed by an unknown key. Add that person's key to your keys file to check it, or decline it.";
    const std::string action = CommandCodec::actionName(m_command.action);
    if (!m_keys.find(m_signer.fingerprint)->allows(m_command.action)) return m_signer.name() + " may not sign " + action + ": machines would refuse it.";
    // the codec reads past fields it does not know; the first signer could hide something from the second that way
    if (CommandCodec::encode(m_command) != m_payload) return "The signed bytes hold something this version cannot show. Update this program, or decline it.";
    return {};
}

CommandReview::Approval CommandReview::approve(std::string_view secretKey, base::TimePoint now) const
{
    if (std::string why = problem(now); !why.empty()) return {{}, std::move(why)};
    const auto sig = CommandSigner::signPayload(m_payload, secretKey);
    if (!sig) return {{}, "Couldn't sign the command with that key."};
    if (sig->key == m_signer.fingerprint) return {{}, "That key signed it first. A different person must sign it second."};
    const CommandKey *mine = m_keys.find(sig->key);
    if (!mine) return {{}, "Your key is not in the keys file: machines would refuse it."};
    if (!mine->allows(m_command.action)) return {{}, mine->signerName() + " may not sign " + CommandCodec::actionName(m_command.action) + ": machines would refuse it."};
    Json o;
    o.set("key", sig->key).set("public_key", Crypto::toBase64(CommandSigner::publicKeyOf(secretKey))).set("signature", Crypto::toBase64(sig->signature));
    return {o.dump(), {}};
}

// Only two lists of named machines can be told apart from here; which machines are in a group is the agents' to know.
bool CommandReview::mayOverlap(const Command &a, const Command &b)
{
    const bool named = !a.allMachines && !b.allMachines && a.hostGroups.empty() && b.hostGroups.empty();
    if (!named) return true;
    return std::any_of(a.machines.begin(), a.machines.end(), [&](const std::string &m) { return std::find(b.machines.begin(), b.machines.end(), m) != b.machines.end(); });
}

std::vector<std::string> CommandReview::overtakes(const std::vector<CommandReview> &waiting) const
{
    std::vector<std::string> ids;
    for (const CommandReview &o : waiting)
        if (o.m_command.serial < m_command.serial && mayOverlap(o.m_command, m_command)) ids.push_back(o.m_command.id);
    return ids;
}

} // namespace updraft::fleet
