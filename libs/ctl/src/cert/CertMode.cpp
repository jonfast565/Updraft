#include "CertMode.h"

#include "updraft/base/Text.h"
#include "updraft/fleet/ApprovalMode.h"

#include <string>

using namespace updraft;
using base::Text;

int CertMode::run() const
{
    std::string why;
    const auto to = fleet::ApprovalMode::parse(word(1));

    if (!to)
    {
        return bad("mode takes central, two-people or people");
    }

    auto currentEditor = editor(&why);

    if (!currentEditor)
    {
        return fail(why);
    }

    const auto change = fleet::ApprovalMode::change(*to, currentEditor->file());

    for (const auto& [id, may] : change.may)
    {
        if (why = currentEditor->allow(id, may); !why.empty())
        {
            return fail(why);
        }

        m_w.out << id << " may now: " << (may.empty() ? "nothing" : Text::join(may, ", ")) << "\n";
    }

    if (why = currentEditor->twoPeople(change.needsTwo); !why.empty())
    {
        return fail(why);
    }

    return save(
        *currentEditor,
        "mode " + word(1) +
            (change.needsTwo.empty() ? "" : ". Two people have to approve: " + Text::join(change.needsTwo, ", ")));
}
