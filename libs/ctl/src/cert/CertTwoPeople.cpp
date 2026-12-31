#include "CertTwoPeople.h"

#include "updraft/base/Text.h"
#include "updraft/fleet/CommandCodec.h"
#include "updraft/fleet/Rights.h"

#include <string>
#include <vector>

using namespace updraft;
using base::Text;

int CertTwoPeople::run() const
{
    std::vector<std::string> actions;

    for (const std::string& part : Text::split(word(1), ','))
    {
        const std::string trimmed = Text::trimmed(part);

        if (trimmed.empty())
        {
            continue;
        }

        const auto action = fleet::CommandCodec::actionFromName(trimmed);

        if (!action)
        {
            return bad("\"" + trimmed + "\" is not a command");
        }

        if (fleet::Rights::find(*action)->live)
        {
            return bad(trimmed + " is a live session: it can't wait for a second person");
        }

        actions.push_back(trimmed);
    }

    std::string why;
    auto currentEditor = editor(&why);

    if (!currentEditor)
    {
        return fail(why);
    }

    if (why = currentEditor->twoPeople(actions); !why.empty())
    {
        return fail(why);
    }

    return save(*currentEditor, actions.empty() ? "no command needs two people"
                                                : "two people have to approve: " + Text::join(actions, ", "));
}
