#include "CertRevoke.h"

#include <string>

using namespace updraft;

int CertRevoke::run() const
{
    std::string why;
    auto currentEditor = editor(&why);

    if (!currentEditor)
    {
        return fail(why);
    }

    const std::string end = atTheLatest(currentEditor->file().find(word(1)));

    if (why = currentEditor->revoke(word(1)); !why.empty())
    {
        return fail(why);
    }

    return save(*currentEditor,
                "revoked " + word(1) +
                    ". Policies and releases it approved are now invalid: approve those still in use again" + end);
}
