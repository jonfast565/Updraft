#include "CertAllow.h"

#include "updraft/base/Text.h"

#include <string>

using namespace updraft;
using base::Text;

int CertAllow::run() const
{
    std::string why;
    const auto may = rights(&why);

    if (may.empty())
    {
        return bad(why);
    }

    auto currentEditor = editor(&why);

    if (!currentEditor)
    {
        return fail(why);
    }

    if (why = currentEditor->allow(word(1), may); !why.empty())
    {
        return fail(why);
    }

    if (m_p.isSet("machine"))
    {
        if (why = currentEditor->reach(word(1), m_p.values("machine")); !why.empty())
        {
            return fail(why);
        }
    }

    return save(*currentEditor, word(1) + " may now: " + Text::join(may, ", "));
}
