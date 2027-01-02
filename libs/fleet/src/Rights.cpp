#include "updraft/fleet/Rights.h"

#include "updraft/fleet/CommandCodec.h"

#include <algorithm>

namespace updraft::fleet
{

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
        {
            A::Files,
            true,
            false,
            false,
            true
        },
        {
            A::FileJob,
            true,
            false,
            true,
            false
        }, // without a person only in the folder each machine's owner named (BuildFolder)
    };

    return kTable;
}

const Rights::Entry* Rights::find(CommandAction a)
{
    auto hasAction = [a](const Entry& e)
    {
        return e.action == a;
    };

    const auto it = std::find_if(table().begin(), table().end(), std::move(hasAction));

    return it == table().end() ? nullptr : &*it;
}

std::string Rights::of(CommandAction a)
{
    return Right::forCommand(CommandCodec::actionName(a));
}

std::vector<std::string> Rights::automated()
{
    std::vector<std::string> commands;

    for (const Entry& entry : table())
    {
        if (entry.automation)
        {
            commands.push_back(of(entry.action));
        }
    }

    return commands;
}

std::vector<std::string> Rights::possible(Account::Kind kind)
{
    if (kind == Account::Kind::Automation)
    {
        return automated();
    }

    const bool service = kind == Account::Kind::Service;
    std::vector<std::string> can{ Right::kPolicy, Right::kSoftware, Right::kSettings, Right::kRelease };

    if (service)
    {
        can.emplace_back(Right::kActivation);
    }
    else
    {
        for (const char* right : { Right::kGrant, Right::kEnroll, Right::kProtectedSettings, Right::kUnlimitedTime })
        {
            can.emplace_back(right);
        }
    }

    for (const Entry& entry : table())
    {
        if (!service && entry.person)
        {
            can.push_back(of(entry.action));
        }
    }

    return can;
}

bool Rights::may(const Account& account, CommandAction a)
{
    const Entry* entry = find(a);

    return entry && entry->holds(account.kind) && account.allows(of(a));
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

// Automation approves what runs once, now and alone: it is nobody's second signature, and leaves nothing behind that
// goes on running.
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

    const auto matches = [&](const Account& a)
    {
        return a.id != mine->id && a.kind != Account::Kind::Automation && may(a, action) &&
               (!longer || a.allows(Right::kUnlimitedTime));
    };

    const bool another = std::any_of(all.begin(), all.end(), matches);

    return another ? std::string() : "Nobody else in the trust file may approve " + name + '.';
}

} // namespace updraft::fleet
