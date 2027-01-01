#include "updraft/results/PushKind.h"

namespace updraft::results
{

const std::vector<PushKind>& PushKind::all()
{
    static const std::vector<PushKind> table =
    {
        {
            "run-script",
            "script",
            Text::Output,
            GroupBy::Output
        },
        {
            "packages",
            "OS packages job",
            Text::Output,
            GroupBy::Output
        },
        {
            "install",
            "install",
            Text::InstallLog,
            GroupBy::Outcome
        },
        {
            "rollback",
            "rollback",
            Text::InstallLog,
            GroupBy::Outcome
        },
        {
            "uninstall",
            "removal",
            Text::InstallLog,
            GroupBy::Outcome
        },
        {
            "fetch",
            "download",
            Text::Output,
            GroupBy::Outcome
        },
        {
            "vm",
            "VM job",
            Text::Output,
            GroupBy::Outcome
        },
        {
            "netboot",
            "network boot",
            Text::Output,
            GroupBy::Outcome
        },
        {
            "collect",
            "file collection",
            Text::Output,
            GroupBy::Outcome
        },
        {
            "file-job",
            "file operation",
            Text::None,
            GroupBy::Outcome
        },
        {
            "check-now",
            "check",
            Text::None,
            GroupBy::Outcome
        },
        {
            "pause",
            "pause",
            Text::None,
            GroupBy::Outcome
        },
        {
            "resume",
            "resume",
            Text::None,
            GroupBy::Outcome
        },
        {
            "wake",
            "wake",
            Text::None,
            GroupBy::Outcome
        },
        {
            "job",
            "job control",
            Text::None,
            GroupBy::Outcome
        },
        {
            "message",
            "message",
            Text::None,
            GroupBy::Outcome
        },
        {
            "local-account",
            "account change",
            Text::None,
            GroupBy::Outcome
        },
    };

    return table;
}

const PushKind& PushKind::of(std::string_view action)
{
    static const PushKind other{ "", "push", Text::Output, GroupBy::Outcome };

    for (const PushKind& k : all())
    {
        if (k.action == action)
        {
            return k;
        }
    }

    return other;
}

} // namespace updraft::results
