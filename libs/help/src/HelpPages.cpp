#include "updraft/help/HelpPages.h"

namespace updraft::help
{

const std::vector<HelpPages::Page>& HelpPages::all()
{
    static const std::vector<Page> pages =
    {
        {
            "console.overview",
            "find-your-way"
        },
        {
            "console.machines",
            "add-a-machine"
        },
        {
            "agent.updates",
            "what-updraft-does"
        },
    };

    return pages;
}

std::string HelpPages::topicOf(std::string_view page)
{
    for (const Page& entry : all())
    {
        if (page == entry.page)
        {
            return entry.topic;
        }
    }

    return kFirst;
}

} // namespace updraft::help
