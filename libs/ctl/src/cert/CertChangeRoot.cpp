#include "CertChangeRoot.h"

#include <string>
#include <utility>

using namespace updraft;

int CertChangeRoot::run() const
{
    std::string why;

    for (const char* need : { "new-root", "new-root-key" })
    {
        if (!m_p.isSet(need))
        {
            return bad(std::string("this needs --") + need + " FILE");
        }
    }

    auto currentEditor = editor(&why);

    if (!currentEditor)
    {
        return fail(why);
    }

    auto next = issuer(m_p.value("new-root"), m_p.value("new-root-key"), &why);

    if (!next)
    {
        return fail(why);
    }

    RootChain chain;

    if (!m_from.roots.empty())
    {
        auto have = RootChain::parse(m_from.roots, &why);

        if (!have)
        {
            return fail("roots.json: " + why);
        }

        chain = std::move(*have);
    }

    const std::string name = next->certificate().name();

    if (why = currentEditor->changeRoot(std::move(*next), &chain); !why.empty())
    {
        return fail(why);
    }

    return save(
        *currentEditor,
        "the root is now " + name +
            ". Machines follow it by themselves. Set up new ones with its certificate, and keep the old key safe: machines that know only the old root still trust it",
        chain.dump());
}
