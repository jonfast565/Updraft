#include "updraft/fleet/CommandVerifier.h"

#include "updraft/fleet/CommandCodec.h"
#include "updraft/fleet/CommandContext.h"
#include "updraft/fleet/CommandEnvelope.h"
#include "updraft/fleet/Rights.h"
#include "updraft/fleet/SerialsJson.h"
#include "updraft/fleet/VerifiedCommand.h"

#include <algorithm>

namespace updraft::fleet
{

VerifiedCommand CommandVerifier::refuse(std::string why, std::string code)
{
    VerifiedCommand command;
    command.error = std::move(why);
    command.code = std::move(code);

    return command;
}

VerifiedCommand CommandVerifier::someoneElses()
{
    VerifiedCommand command;
    command.notForThisMachine = true;
    command.error = "not addressed to this machine";

    return command;
}

std::string CommandVerifier::policyError(const Command& c, const CommandContext& ctx)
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

std::vector<Approver> CommandVerifier::namedKeys(const CommandEnvelope& env, const Trust& trust)
{
    std::vector<Approver> out;

    for (const Signature& s : env.signatures)
    {
        out.push_back(Approver::of(trust, s.key));
    }

    return out;
}

Approver CommandVerifier::approverOf(const Account& a, const CommandEnvelope& env)
{
    for (const Signature& signature : env.signatures)
    {
        const auto isItsKey = [&](const AccountCertificate& certificate)
        {
            return certificate.fingerprint() == signature.key;
        };

        const auto found = std::find_if(a.certificates.begin(), a.certificates.end(), isItsKey);
        if (found != a.certificates.end())
        {
            return { a.id, a.label, signature.key, found->key };
        }
    }

    return { a.id, a.label, {}, {} };
}

// Whether the accounts that signed may order this action on this machine, and are enough. One that may not counts for
// nothing; the one that asks for it has to be among those that may.
VerifiedCommand CommandVerifier::authorize(const Command& c, const CommandEnvelope& env, const Trust& trust,
                                           const std::vector<const Account*>& approvers, const std::string& machineId)
{
    const auto hasId = [&](const Account* a)
    {
        return a->id == c.account;
    };

    if (std::none_of(approvers.begin(), approvers.end(), hasId))
    {
        return refuse("it names " + c.account + ", who did not approve it", "bad-signature");
    }

    const std::string action = CommandCodec::actionName(c.action);
    const Account* unable = nullptr;
    VerifiedCommand command;

    for (const Account* a : approvers)
    {
        if (a->kind == Account::Kind::Automation && a->id != c.account)
        {
            continue; // added to somebody else's command: it would be among those who can read the answer
        }

        if (Rights::may(*a, c) && a->covers(machineId))
        {
            command.approvedBy.approvers.push_back(approverOf(*a, env));
        }
        else if (!unable || a->id == c.account)
        {
            unable = a;
        }
    }

    const std::size_t able = command.approvedBy.approvers.size();
    const std::size_t need = c.needsTwo ? 2 : 1;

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

    command.command = c;
    return command;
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
    {
        // nobody vouches for the payload: it is not even read
        VerifiedCommand command = refuse(who.error, who.code);
        command.refusedKeys = namedKeys(*env, trust);

        return command;
    }

    std::string why;
    const auto cmd = CommandCodec::decode(env->payload, &why);

    if (!cmd)
    {
        return refuse(why);
    }

    if (std::string text = policyError(*cmd, ctx); !text.empty())
    {
        return refuse(text);
    }

    if (!cmd->targets(ctx.machineId, ctx.hostGroups))
    {
        return someoneElses();
    }

    VerifiedCommand command = cmd->serial > highestAllowedSerial(ctx.now)
                                  ? refuse("command serial is too far ahead of the clock", "serial-ahead")
                                  : authorize(*cmd, *env, trust, who.approvers, ctx.machineId);

    if (command.command && !ctx.automation && trust.file()->find(cmd->account)->kind == Account::Kind::Automation)
    {
        command = refuse("commands that no person approved are off here", "automation-off");
        command.spent = cmd;
    }

    if (command.command)
    {
        return command;
    }

    command.refusedId = cmd->id;
    command.refusedKeys = namedKeys(*env, trust);
    return command;
}

} // namespace updraft::fleet
