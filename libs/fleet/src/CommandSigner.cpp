#include "updraft/fleet/CommandSigner.h"

#include "updraft/base/Crypto.h"

#include <algorithm>

namespace updraft::fleet
{

using base::Crypto;

namespace
{

VerifiedCommand refuse(std::string why, std::string code = {})
{
    VerifiedCommand v;
    v.error = std::move(why);
    v.code = std::move(code);
    return v;
}

VerifiedCommand someoneElses()
{
    VerifiedCommand v;
    v.notForThisMachine = true;
    v.error = "not addressed to this machine";
    return v;
}

std::string policyError(const Command& c, const CommandContext& ctx)
{
    if (ctx.now >= c.expires)
    {
        return "command expired";
    }

    if (ctx.now < c.issued - std::chrono::seconds(300))
    {
        return "command issued in the future";
    }

    const Serials& used = c.needsTwo ? ctx.serialsOfTwo : ctx.serials;
    const auto last = used.find(c.account);
    return last != used.end() && c.serial <= last->second ? "command serial already seen" : std::string();
}

std::vector<Approver> namedKeys(const CommandEnvelope& env, const Trust& trust)
{
    std::vector<Approver> out;

    for (const Signature& s : env.signatures)
    {
        out.push_back(Approver::of(trust, s.key));
    }

    return out;
}

Approver approverOf(const Account& a, const CommandEnvelope& env)
{
    for (const Signature& s : env.signatures)
    {
        for (const AccountCertificate& c : a.certificates)
        {
            if (c.fingerprint() == s.key)
            {
                return { a.id, a.label, s.key, c.key };
            }
        }
    }

    return { a.id, a.label, {}, {} };
}

// Whether the accounts that signed may order this action on this machine, and are enough. One that may not counts for nothing; the one
// that asks for it has to be among those that may.
VerifiedCommand authorize(const Command& c, const CommandEnvelope& env, const Trust& trust,
                          const std::vector<const Account*>& approvers, const std::string& machineId)
{
    if (std::none_of(approvers.begin(), approvers.end(),
                     [&](const Account* a)
                     {
                         return a->id == c.account;
                     }))
    {
        return refuse("it names " + c.account + ", who did not approve it", "bad-signature");
    }

    const std::string action = CommandCodec::actionName(c.action);
    const Account* unable = nullptr;
    VerifiedCommand v;

    for (const Account* a : approvers)
    {
        if (a->kind == Account::Kind::Automation && a->id != c.account)
        {
            continue; // added to somebody else's command: it would be among those who can read the answer
        }

        if (Rights::may(*a, c) && a->covers(machineId))
        {
            v.approvedBy.approvers.push_back(approverOf(*a, env));
        }
        else if (!unable || a->id == c.account)
        {
            unable = a;
        }
    }

    const std::size_t able = v.approvedBy.approvers.size(), need = c.needsTwo ? 2 : 1;

    if (unable && (unable->id == c.account || able < need))
    {
        return refuse(unable->name() + " may not approve " + action +
                          (!unable->covers(machineId)                  ? " for this machine"
                           : !Rights::may(*unable, c.action)           ? ""
                           : unable->kind == Account::Kind::Automation ? " without a person"
                                                                       : " for so long"),
                      "not-allowed");
    }

    if (able < need || (!c.needsTwo && Rights::needsTwo(trust, c.action)))
    {
        return refuse(action + " needs a second approval from another person", "cosign-missing");
    }

    v.command = c;
    return v;
}

} // namespace

base::Json SerialsJson::of(const Serials& serials)
{
    base::Json o
    {
        base::Json::Object{}
    };

    for (const auto& [account, serial] : serials)
    {
        o.set(account, serial);
    }

    return o;
}

std::optional<Serials> SerialsJson::read(const base::Json& o)
{
    if (!o.isObject())
    {
        return std::nullopt;
    }

    Serials out;

    for (const auto& [account, serial] : o.object())
    {
        if (!serial.integer() || *serial.integer() < 1)
        {
            return std::nullopt;
        }

        out[account] = *serial.integer();
    }

    return out;
}

base::Json VerifiedCommand::refusal(const std::string& machine, std::string_view envelope) const
{
    if (command || code.empty())
    {
        return {};
    }

    base::Json r;
    r.set("type", "command_result")
        .set("machine", machine)
        .set("outcome", "refused")
        .set("code", code)
        .set("final", true);

    // An id is believed only from a payload an account vouches for; otherwise the server can match the bytes itself.
    const auto env = CommandEnvelope::parse(envelope);
    if (!refusedId.empty())
    {
        r.set("command", refusedId);
    }
    else if (env)
    {
        r.set("payload_sha256", Crypto::sha256Hex(env->payload));
    }

    base::Json keys = base::Json::Array{};

    for (const Approver& s : refusedKeys)
    {
        keys.push(s.fingerprint);
    }

    if (keys.size() > 0)
    {
        r.set("signers", std::move(keys));
    }

    return r;
}

std::string CommandSigner::publicKeyOf(std::string_view secretKey)
{
    if (secretKey.size() != Crypto::kSecretKeyBytes)
    {
        return {};
    }

    return std::string(secretKey.substr(secretKey.size() - Crypto::kPublicKeyBytes));
}

std::optional<Signature> CommandSigner::signPayload(std::string_view payload, std::string_view secretKey)
{
    return Signature::make(DocumentKind::Command, payload, secretKey);
}

std::string CommandSigner::envelope(const Command& c, std::string_view secretKey)
{
    if (!Account::validId(c.account))
    {
        return {};
    }

    const std::string payload = CommandCodec::encode(c);
    const auto s = signPayload(payload, secretKey);
    return s ? CommandEnvelope{ payload, { *s } }.dump() : std::string();
}

std::string CommandSigner::sign(const Command& c, std::string_view secretKey)
{
    return c.needsTwo ? std::string() : envelope(c, secretKey);
}

std::string CommandSigner::approveFirst(Command c, std::string_view secretKey)
{
    c.needsTwo = true;
    return envelope(c, secretKey);
}

std::int64_t CommandVerifier::highestAllowedSerial(base::TimePoint now)
{
    return std::chrono::duration_cast<std::chrono::seconds>((now + kMaxSerialLead).time_since_epoch()).count();
}

VerifiedCommand CommandVerifier::verify(std::string_view envelope, const Trust& trust, const CommandContext& ctx)
{
    const auto env = CommandEnvelope::parse(envelope);

    if (!env)
    {
        return refuse("malformed command envelope");
    }

    const Trust::Verdict who = trust.approversOf(DocumentKind::Command, env->payload, env->signatures, ctx.now);

    if (!who.ok())
    { // nobody vouches for the payload: it is not even read
        VerifiedCommand v = refuse(who.error, who.code);
        v.refusedKeys = namedKeys(*env, trust);
        return v;
    }

    std::string why;
    const auto cmd = CommandCodec::decode(env->payload, &why);

    if (!cmd)
    {
        return refuse(why);
    }

    if (std::string e = policyError(*cmd, ctx); !e.empty())
    {
        return refuse(e);
    }

    if (!cmd->targets(ctx.machineId, ctx.hostGroups))
    {
        return someoneElses();
    }

    VerifiedCommand v = cmd->serial > highestAllowedSerial(ctx.now)
                            ? refuse("command serial is too far ahead of the clock", "serial-ahead")
                            : authorize(*cmd, *env, trust, who.approvers, ctx.machineId);

    if (v.command && !ctx.automation && trust.file()->find(cmd->account)->kind == Account::Kind::Automation)
    {
        v = refuse("commands that no person approved are off here", "automation-off");
        v.spent = cmd;
    }

    if (v.command)
    {
        return v;
    }

    v.refusedId = cmd->id;
    v.refusedKeys = namedKeys(*env, trust);
    return v;
}

std::optional<Command> SentCommand::read(std::string_view envelope, std::string_view id, const Trust& trust,
                                         base::TimePoint now, std::string* why)
{
    const auto refuse = [why](const char* text)
    {
        *why = text;
        return std::nullopt;
    };

    const auto e = CommandEnvelope::parse(envelope);

    if (!e)
    {
        return refuse("The server's answer is not valid.");
    }

    if (!trust.approversOf(DocumentKind::Command, e->payload, e->signatures, now).ok())
    {
        return refuse("It isn't approved by anybody in the trust file.");
    }

    std::string error;
    auto c = CommandCodec::decode(e->payload, &error);

    if (!c)
    {
        *why = error;
        return std::nullopt;
    }

    if (c->id != id)
    {
        return refuse("The server gave back a different command.");
    }

    return c;
}

SentCommand::Kind SentCommand::kind(std::string_view envelope, std::string_view id, const Trust& trust)
{
    const auto e = CommandEnvelope::parse(envelope);

    if (!e || !trust.file())
    {
        return Kind::Unknown;
    }

    for (const auto& s : e->signatures)
    {
        const Account* a = trust.file()->holder(s.key);
        const auto c = a ? approvedCommand(*a, *e, s, trust) : std::nullopt;

        if (!c || c->id != id)
        {
            continue;
        }

        const bool script = c->action == CommandAction::RunScript;

        if (a->kind == Account::Kind::Person)
        {
            return script ? Kind::Script : Kind::Other;
        }

        if (a->kind == Account::Kind::Automation && script && !c->needsTwo && e->signatures.size() == 1)
        {
            return Kind::AutomaticScript;
        }
    }

    return Kind::Unknown;
}

// The command, when this account sent it. First the signature, on a day when its certificate was good; only then what the command says of its own day.
std::optional<Command> SentCommand::approvedCommand(const Account& a, const CommandEnvelope& e, const Signature& s,
                                                    const Trust& trust)
{
    const auto good = [&](base::TimePoint at)
    {
        return trust.approversOf(DocumentKind::Command, e.payload, { s }, at).ok();
    };

    const auto listed = std::find_if(a.certificates.begin(), a.certificates.end(),
                                     [&](const AccountCertificate& c)
                                     {
                                         return c.fingerprint() == s.key;
                                     });
    if (listed == a.certificates.end() || !good(listed->from))
    {
        return std::nullopt;
    }

    std::string why;
    auto c = CommandCodec::decode(e.payload, &why);
    return c && c->account == a.id && good(c->issued) ? c : std::nullopt;
}

} // namespace updraft::fleet
