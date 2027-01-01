#include "updraft/help/HelpPages.h"

namespace updraft::help
{

const std::vector<HelpPages::Page>& HelpPages::all()
{
    static const std::vector<Page> pages =
    {
        {
            "console.begin",
            "set-up-a-fleet"
        },
        {
            "console.overview",
            "find-your-way"
        },
        {
            "console.machines",
            "look-after-a-machine"
        },
        {
            "console.joining",
            "add-a-machine"
        },
        {
            "console.machine-settings",
            "machine-settings"
        },
        {
            "console.software",
            "offer-a-package"
        },
        {
            "console.categories",
            "group-machines"
        },
        {
            "console.installed",
            "roll-out-a-version"
        },
        {
            "console.assigned",
            "assign-software"
        },
        {
            "console.package",
            "make-a-package"
        },
        {
            "console.rollouts",
            "roll-out-a-version"
        },
        {
            "console.commands",
            "look-after-a-machine"
        },
        {
            "console.schedules",
            "schedules"
        },
        {
            "console.transfers",
            "files-on-a-machine"
        },
        {
            "console.waiting",
            "two-people"
        },
        {
            "console.scripts",
            "run-a-script"
        },
        {
            "console.compliance",
            "compliance-rules"
        },
        {
            "console.activity",
            "find-your-way"
        },
        {
            "console.settings",
            "find-your-way"
        },
        {
            "console.settings.server",
            "set-up-a-fleet"
        },
        {
            "console.keys.main",
            "keys"
        },
        {
            "console.keys.mine",
            "approval-key"
        },
        {
            "console.settings.publishing",
            "roll-out-a-version"
        },
        {
            "console.settings.alerts",
            "alerts"
        },
        {
            "console.settings.screens",
            "terminal-and-screen"
        },
        {
            "console.settings.notifications",
            "find-your-way"
        },
        {
            "console.settings.colors",
            "find-your-way"
        },
        {
            "console.accounts",
            "accounts-and-roles"
        },
        {
            "console.keys.approving",
            "let-the-server-approve"
        },
        {
            "console.keys.programs",
            "keys"
        },
        {
            "console.keys.github",
            "github-releases"
        },
        {
            "console.keys.machines",
            "keys"
        },
        {
            "console.keys.lost",
            "lost-or-stolen-key"
        },
        {
            "console.terminal",
            "terminal-and-screen"
        },
        {
            "console.desktop",
            "terminal-and-screen"
        },
        {
            "console.manage",
            "look-after-a-machine"
        },
        {
            "console.files",
            "files-on-a-machine"
        },
        {
            "console.results",
            "run-a-script"
        },
        {
            "console.editor",
            "run-a-script"
        },
        {
            "agent.updates",
            "updates"
        },
        {
            "agent.software",
            "get-software"
        },
        {
            "agent.history",
            "history"
        },
        {
            "agent.computer",
            "updates"
        },
        {
            "agent.programs",
            "updates"
        },
        {
            "agent.files",
            "files-here"
        },
        {
            "agent.settings",
            "settings-here"
        },
        {
            "packager",
            "make-a-package"
        },
        {
            "ide",
            "write-an-installer"
        },
    };

    return pages;
}

std::string HelpPages::topicOf(std::string_view page)
{
    const Page* entry = find(page);

    return entry ? entry->topic : kFirst;
}

const HelpPages::Page* HelpPages::find(std::string_view page)
{
    for (const Page& entry : all())
    {
        if (page == entry.page)
        {
            return &entry;
        }
    }

    return nullptr;
}

} // namespace updraft::help
