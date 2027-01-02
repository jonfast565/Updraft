#include "updraft/fleet/BuildFolder.h"

namespace updraft::fleet
{

std::string BuildFolder::refusal(const Trust& trust, const Command& c, const std::string& folder, std::string* within)
{
    within->clear();

    const Account* account = trust.file() ? trust.file()->find(c.account) : nullptr;
    if (account && account->kind != Account::Kind::Automation)
    {
        return {};
    }

    if (folder.empty())
    {
        return "build-folder-off";
    }

    *within = folder;

    return c.fileJob.op.travels() ? "" : "build-folder";
}

} // namespace updraft::fleet
