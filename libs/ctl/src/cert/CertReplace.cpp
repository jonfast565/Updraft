#include "CertReplace.h"

#include <string>

using namespace updraft;

int CertReplace::run() const
{
    std::string why;
    const auto request = readRequest(word(2), &why);

    if (!request)
    {
        return bad(why);
    }

    auto currentEditor = editor(&why);

    if (!currentEditor)
    {
        return fail(why);
    }

    if (why = unproven(*request); !why.empty())
    {
        return fail(why);
    }

    const Account* old = currentEditor->file().find(word(1));
    const auto currentValidity = validity(old ? daysOf(*old) : kDays, &why);

    if (!currentValidity)
    {
        return bad(why);
    }

    const int gone = currentEditor->forgetReleasesOf(word(1), m_from.releases);
    const std::string end = atTheLatest(old);

    if (why = currentEditor->replace(word(1), request->request(), *currentValidity); !why.empty())
    {
        return fail(why);
    }

    return save(
        *currentEditor,
        word(1) + " is revoked, and " + request->account() + " has its rights, until " + day(currentValidity->until) +
            ". What " + word(1) + " approved is no longer valid: review what is still in use and approve it again" +
            (gone ? " (" + std::to_string(gone) + " release(s) had outlived a certificate; those too)" : "") + end);
}
