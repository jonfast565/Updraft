#include "updraft/fleet/Signers.h"

#include <algorithm>

namespace updraft::fleet {

std::string Signer::name() const
{
    if (!label.empty()) return label;
    return account.empty() ? "unknown key " + KeyFingerprint::shortForm(fingerprint) : account;
}

Signer Signer::of(const Trust &trust, std::string_view fingerprint)
{
    const Account *a = trust.file() ? trust.file()->holder(fingerprint) : nullptr;
    if (!a) return {{}, {}, std::string(fingerprint)};
    const auto c = std::find_if(a->certificates.begin(), a->certificates.end(), [&](const AccountCertificate &one) { return one.fingerprint() == fingerprint; });
    return {a->id, a->label, std::string(fingerprint), c == a->certificates.end() ? std::string() : c->key};
}

std::vector<std::string> SignedBy::keys() const
{
    std::vector<std::string> all;
    for (const Signer &s : signers) if (!s.key.empty()) all.push_back(s.key);
    return all;
}

std::string SignedBy::describe() const
{
    if (signers.empty()) return "an unknown signer";   // nothing was verified: never a claim that something was
    std::string text = signers.front().name();
    for (std::size_t i = 1; i < signers.size(); ++i) text += (i + 1 == signers.size() ? " and " : ", ") + signers[i].name();
    return text;
}

const std::vector<Rights::Entry> &Rights::table()
{
    using A = CommandAction;
    static const std::vector<Entry> kTable{
        // action        person  service  live
        {A::CheckNow,    true,   false,   false},
        {A::Pause,       true,   false,   false},
        {A::Resume,      true,   false,   false},
        {A::Install,     true,   false,   false},
        {A::Rollback,    true,   false,   false},
        {A::RunScript,   true,   false,   false},
        {A::Fetch,       true,   false,   false},
        {A::Netboot,     true,   false,   false},
        {A::Packages,    true,   false,   false},
        {A::Vm,          true,   false,   false},
        {A::Job,         true,   false,   false},
        {A::Desktop,     true,   false,   true},
        {A::Macro,       true,   false,   false},
        {A::Terminal,    true,   false,   true},
        {A::Restart,     true,   false,   false},
        {A::Collect,     true,   false,   false},
        {A::Wake,        true,   false,   false},
        {A::Uninstall,   true,   false,   false},
        {A::Message,     true,   false,   false},
        {A::LocalAccount, true,  false,   false},
        {A::Manage,      true,   false,   true},
    };
    return kTable;
}

const Rights::Entry *Rights::find(CommandAction a)
{
    const auto it = std::find_if(table().begin(), table().end(), [a](const Entry &e) { return e.action == a; });
    return it == table().end() ? nullptr : &*it;
}

std::string Rights::of(CommandAction a) { return Right::forCommand(CommandCodec::actionName(a)); }

std::vector<std::string> Rights::possible(Account::Kind kind)
{
    const bool service = kind == Account::Kind::Service;
    std::vector<std::string> can{Right::kPolicy, Right::kSoftware, Right::kSettings, Right::kRelease};
    if (service) can.emplace_back(Right::kActivation);
    else for (const char *r : {Right::kGrant, Right::kEnrol, Right::kProtectedSettings, Right::kUnlimitedTime}) can.emplace_back(r);
    for (const Entry &e : table()) if (!service && e.person) can.push_back(of(e.action));
    return can;
}

bool Rights::may(const Account &account, CommandAction a)
{
    const Entry *e = find(a);
    return e && (account.kind == Account::Kind::Person ? e->person : e->service) && account.allows(of(a));
}

bool Rights::may(const Account &account, const Command &c) { return may(account, c.action) && (!c.unusuallyLong() || account.allows(Right::kUnlimitedTime)); }

bool Rights::needsTwo(const Trust &trust, CommandAction a) { return trust.file() && trust.file()->needsTwo(CommandCodec::actionName(a)); }

std::string Rights::signingProblem(const Trust &trust, CommandAction action, std::string_view fingerprint, bool cosign, bool longer)
{
    const std::string name = CommandCodec::actionName(action);
    if (!trust.file()) return "This computer has no trust file yet.";
    const Account *mine = trust.file()->holder(fingerprint);
    if (!mine) return "Your key belongs to no account in the trust file: machines would refuse the command.";
    if (!may(*mine, action)) return mine->name() + " may not sign " + name + ": machines would refuse it.";
    if (longer && !mine->allows(Right::kUnlimitedTime)) return mine->name() + " may not sign for so long: that needs the right " + Right::kUnlimitedTime + ".";
    if (!cosign) return needsTwo(trust, action) ? name + " needs two signatures." : std::string();
    if (find(action)->live) return name + " can't wait for a second signature.";
    const auto &all = trust.file()->accounts;
    const bool another = std::any_of(all.begin(), all.end(), [&](const Account &a) { return a.id != mine->id && may(a, action) && (!longer || a.allows(Right::kUnlimitedTime)); });
    return another ? std::string() : "Nobody else in the trust file may sign " + name + '.';
}

} // namespace updraft::fleet
