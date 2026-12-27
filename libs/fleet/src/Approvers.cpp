#include "updraft/fleet/Approvers.h"

#include <algorithm>

namespace updraft::fleet
{

std::string Approver::name() const
{
    if (!label.empty())
    {
        return label;
    }

    return account.empty() ? "unknown key " + KeyFingerprint::shortForm(fingerprint) : account;
}

Approver Approver::of(const Trust& trust, std::string_view fingerprint)
{
    const Account* a = trust.file() ? trust.file()->holder(fingerprint) : nullptr;

    if (!a)
    {
        return { {}, {}, std::string(fingerprint) };
    }

    const auto c = std::find_if(a->certificates.begin(), a->certificates.end(),
                                [&](const AccountCertificate& one)
                                {
                                    return one.fingerprint() == fingerprint;
                                });
    return { a->id, a->label, std::string(fingerprint), c == a->certificates.end() ? std::string() : c->key };
}

std::vector<std::string> ApprovedBy::keys() const
{
    std::vector<std::string> all;

    for (const Approver& s : approvers)
    {
        if (!s.key.empty())
        {
            all.push_back(s.key);
        }
    }

    return all;
}

std::string ApprovedBy::describe() const
{
    if (approvers.empty())
    {
        return "an unknown approver"; // nothing was verified: never a claim that something was
    }

    std::string text = approvers.front().name();

    for (std::size_t i = 1; i < approvers.size(); ++i)
    {
        text += (i + 1 == approvers.size() ? " and " : ", ") + approvers[i].name();
    }

    return text;
}

const std::vector<Rights::Entry>& Rights::table()
{
    using A = CommandAction;

    static const std::vector<Entry> kTable
    {
        // action        person  service  automation  live
        {
            A::CheckNow,
            true,
            false,
            true,
            false
        },
        {
            A::Pause,
            true,
            false,
            false,
            false
        },
        {
            A::Resume,
            true,
            false,
            false,
            false
        },
        {
            A::Install,
            true,
            false,
            true,
            false
        },
        {
            A::Rollback,
            true,
            false,
            true,
            false
        },
        {
            A::RunScript,
            true,
            false,
            true,
            false
        },
        {
            A::Fetch,
            true,
            false,
            false,
            false
        },
        {
            A::Netboot,
            true,
            false,
            false,
            false
        },
        {
            A::Packages,
            true,
            false,
            true,
            false
        },
        {
            A::Vm,
            true,
            false,
            false,
            false
        },
        {
            A::Job,
            true,
            false,
            true,
            false
        },
        {
            A::Desktop,
            true,
            false,
            false,
            true
        },
        {
            A::Macro,
            true,
            false,
            false,
            false
        },
        {
            A::Terminal,
            true,
            false,
            false,
            true
        },
        {
            A::Restart,
            true,
            false,
            true,
            false
        },
        {
            A::Collect,
            true,
            false,
            false,
            false
        },
        {
            A::Wake,
            true,
            false,
            false,
            false
        },
        {
            A::Uninstall,
            true,
            false,
            false,
            false
        },
        {
            A::Message,
            true,
            false,
            false,
            false
        },
        {
            A::LocalAccount,
            true,
            false,
            false,
            false
        },
        {
            A::Manage,
            true,
            false,
            false,
            true
        },
    };

    return kTable;
}

const Rights::Entry* Rights::find(CommandAction a)
{
    const auto it = std::find_if(table().begin(), table().end(),
                                 [a](const Entry& e)
                                 {
                                     return e.action == a;
                                 });
    return it == table().end() ? nullptr : &*it;
}

std::string Rights::of(CommandAction a)
{
    return Right::forCommand(CommandCodec::actionName(a));
}

std::vector<std::string> Rights::possible(Account::Kind kind)
{
    if (kind == Account::Kind::Automation)
    {
        std::vector<std::string> commands;

        for (const Entry& e : table())
        {
            if (e.automation)
            {
                commands.push_back(of(e.action));
            }
        }

        return commands;
    }

    const bool service = kind == Account::Kind::Service;
    std::vector<std::string> can{ Right::kPolicy, Right::kSoftware, Right::kSettings, Right::kRelease };

    if (service)
    {
        can.emplace_back(Right::kActivation);
    }
    else
    {
        for (const char* r : { Right::kGrant, Right::kEnrol, Right::kProtectedSettings, Right::kUnlimitedTime })
        {
            can.emplace_back(r);
        }
    }

    for (const Entry& e : table())
    {
        if (!service && e.person)
        {
            can.push_back(of(e.action));
        }
    }

    return can;
}

bool Rights::may(const Account& account, CommandAction a)
{
    const Entry* e = find(a);
    return e && e->holds(account.kind) && account.allows(of(a));
}

bool Rights::Entry::holds(Account::Kind kind) const
{
    switch (kind)
    {
    case Account::Kind::Person:
        return person;
    case Account::Kind::Service:
        return service;
    case Account::Kind::Automation:
        break;
    }

    return automation;
}

// Automation approves what runs once, now and alone: it is nobody's second signature, and leaves nothing behind that goes on running.
bool Rights::may(const Account& account, const Command& c)
{
    if (account.kind == Account::Kind::Automation && (c.needsTwo || c.schedule))
    {
        return false;
    }

    return may(account, c.action) && (!c.unusuallyLong() || account.allows(Right::kUnlimitedTime));
}

bool Rights::needsTwo(const Trust& trust, CommandAction a)
{
    return trust.file() && trust.file()->needsTwo(CommandCodec::actionName(a));
}

std::string Rights::approvalProblem(const Trust& trust, CommandAction action, std::string_view fingerprint,
                                    bool needsTwo, bool longer)
{
    const std::string name = CommandCodec::actionName(action);

    if (!trust.file())
    {
        return "This computer has no trust file yet.";
    }

    const Account* mine = trust.file()->holder(fingerprint);

    if (!mine)
    {
        return "Your key belongs to no account in the trust file: machines would refuse the command.";
    }

    if (!may(*mine, action))
    {
        return mine->name() + " may not approve " + name + ": machines would refuse it.";
    }

    if (longer && !mine->allows(Right::kUnlimitedTime))
    {
        return mine->name() + " may not approve for so long: that needs the right " + Right::kUnlimitedTime + ".";
    }

    if (!needsTwo)
    {
        return Rights::needsTwo(trust, action) ? name + " needs two approvals." : std::string();
    }

    if (mine->kind == Account::Kind::Automation)
    {
        return mine->name() + " approves alone: it can't be one of two.";
    }

    if (find(action)->live)
    {
        return name + " can't wait for a second approval.";
    }

    const auto& all = trust.file()->accounts;
    const bool another = std::any_of(all.begin(), all.end(),
                                     [&](const Account& a)
                                     {
                                         return a.id != mine->id && a.kind != Account::Kind::Automation &&
                                                may(a, action) && (!longer || a.allows(Right::kUnlimitedTime));
                                     });
    return another ? std::string() : "Nobody else in the trust file may approve " + name + '.';
}

} // namespace updraft::fleet
