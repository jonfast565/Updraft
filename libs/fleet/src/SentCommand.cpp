#include "updraft/fleet/SentCommand.h"

#include "updraft/fleet/CommandCodec.h"

#include <algorithm>

namespace updraft::fleet
{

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

// The command, when this account sent it. First the signature, on a day when its certificate was good; only then what
// the command says of its own day.
std::optional<Command> SentCommand::approvedCommand(const Account& a, const CommandEnvelope& e, const Signature& s,
                                                    const Trust& trust)
{
    const auto good = [&](base::TimePoint at)
    {
        return trust.approversOf(DocumentKind::Command, e.payload, { s }, at).ok();
    };

    const auto hasFingerprint = [&](const AccountCertificate& c)
    {
        return c.fingerprint() == s.key;
    };

    const auto listed = std::find_if(a.certificates.begin(), a.certificates.end(), hasFingerprint);
    if (listed == a.certificates.end() || !good(listed->from))
    {
        return std::nullopt;
    }

    std::string why;
    auto c = CommandCodec::decode(e.payload, &why);
    return c && c->account == a.id && good(c->issued) ? c : std::nullopt;
}

} // namespace updraft::fleet
