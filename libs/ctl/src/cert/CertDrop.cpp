#include "CertDrop.h"

#include "updraft/model/KeyFingerprint.h"

#include <string>

using namespace updraft;

int CertDrop::run() const
{
    std::string why;
    std::string whole;
    auto currentEditor = editor(&why);

    if (!currentEditor)
    {
        return fail(why);
    }

    const Account* account = currentEditor->file().find(word(1));

    if (!account)
    {
        return fail("there is no account " + word(1));
    }

    for (const AccountCertificate& c : account->certificates)
    {
        if (word(2).size() >= 8 && c.fingerprint().starts_with(word(2)))
        {
            whole = c.fingerprint();
        }
    }

    if (whole.empty())
    {
        return fail(account->id + " has no certificate with that key (updraftctl cert show " + m_p.value("trust") +
                    ")");
    }

    if (why = currentEditor->drop(account->id, whole); !why.empty())
    {
        return fail(why);
    }

    return save(*currentEditor, "dropped " + KeyFingerprint::shortForm(whole) + " of " + word(1) +
                                    ". Approve what it approved and is still in use once more");
}
