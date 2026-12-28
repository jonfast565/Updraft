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

    const auto parsedEnvelope = CommandEnvelope::parse(envelope);

    if (!parsedEnvelope)
    {
        return refuse("The server's answer is not valid.");
    }

    if (!trust.approversOf(DocumentKind::Command, parsedEnvelope->payload, parsedEnvelope->signatures, now).ok())
    {
        return refuse("It isn't approved by anybody in the trust file.");
    }

    std::string error;
    auto decoded = CommandCodec::decode(parsedEnvelope->payload, &error);

    if (!decoded)
    {
        *why = error;

        return std::nullopt;
    }

    if (decoded->id != id)
    {
        return refuse("The server gave back a different command.");
    }

    return decoded;
}

SentCommand::Kind SentCommand::kind(std::string_view envelope, std::string_view id, const Trust& trust)
{
    const auto parsedEnvelope = CommandEnvelope::parse(envelope);

    if (!parsedEnvelope || !trust.file())
    {
        return Kind::Unknown;
    }

    for (const auto& s : parsedEnvelope->signatures)
    {
        const Account* account = trust.file()->holder(s.key);
        const auto currentApprovedCommand =
            account ? approvedCommand(*account, *parsedEnvelope, s, trust) : std::nullopt;

        if (!currentApprovedCommand || currentApprovedCommand->id != id)
        {
            continue;
        }

        const bool script = currentApprovedCommand->action == CommandAction::RunScript;

        if (account->kind == Account::Kind::Person)
        {
            return script ? Kind::Script : Kind::Other;
        }

        if (account->kind == Account::Kind::Automation && script && !currentApprovedCommand->needsTwo &&
            parsedEnvelope->signatures.size() == 1)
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
    auto decoded = CommandCodec::decode(e.payload, &why);

    return decoded && decoded->account == a.id && good(decoded->issued) ? decoded : std::nullopt;
}

} // namespace updraft::fleet
