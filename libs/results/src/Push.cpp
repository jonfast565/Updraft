#include "updraft/results/Push.h"

#include <map>

namespace updraft::results
{

std::string Push::title() const
{
    static const std::map<std::string, std::string> words =
    {
        {
            "run-script",
            "Script"
        },
        {
            "install",
            "Install"
        },
        {
            "rollback",
            "Roll back"
        },
        {
            "uninstall",
            "Remove"
        },
        {
            "check-now",
            "Check now"
        },
        {
            "pause",
            "Pause"
        },
        {
            "resume",
            "Resume"
        },
        {
            "fetch",
            "Download"
        },
        {
            "netboot",
            "Network boot"
        },
        {
            "packages",
            "OS packages:"
        },
        {
            "vm",
            "VMs:"
        },
        {
            "job",
            "Job control:"
        }
    };

    const auto it = words.find(action);
    std::string out = it != words.end() ? it->second : action.empty() ? "Push" : action;

    for (const std::string& part : { subject, action == "install" ? version : std::string() })
    {
        if (!part.empty())
        {
            out += " " + part;
        }
    }

    if (!out.empty() && out.back() == ':')
    {
        out.pop_back();
    }

    return out;
}

} // namespace updraft::results
