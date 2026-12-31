#include "CertRenew.h"

#include "updraft/base/Text.h"
#include "updraft/certs/ReadOut.h"

#include <string>
#include <vector>

using namespace updraft;
using base::Text;
using certs::ReadOut;
using certs::Renewal;

int CertRenew::run() const
{
    if (!word(1).empty())
    {
        return renewOne();
    }

    std::string why;
    const auto currentValidity = validity(kDays, &why);

    if (!currentValidity)
    {
        return bad(why);
    }

    auto currentEditor = editor(&why);

    if (!currentEditor)
    {
        return fail(why);
    }

    const auto done = m_from.renewAll(&*currentEditor, *currentValidity);

    for (const std::string& r : done.refused)
    {
        m_w.err << "not renewed: " << r << "\n";
    }

    if (m_from.leftOut > 0)
    {
        m_w.err << "warning: " << m_from.leftOut
                << " release(s) were too many to look at: approve them again before the old certificates end\n";
    }

    if (done.renewed.empty())
    {
        m_w.out << "every request needs a review first (updraftctl cert status)\n";
        return done.refused.empty() ? kOk : kFail;
    }

    return save(*currentEditor, "renewed until " + day(currentValidity->until) + ": " + Text::join(done.renewed, ", ") +
                                    (done.kept ? "; " + std::to_string(done.kept) + " release(s) stay good" : ""));
}

int CertRenew::renewOne() const
{
    std::string why;
    const auto request = readRequest(word(1), &why);

    if (!request)
    {
        return bad(why);
    }

    auto currentEditor = editor(&why);

    if (!currentEditor)
    {
        return fail(why);
    }

    const Account* there = currentEditor->file().find(request->account());
    const auto currentValidity = validity(there ? daysOf(*there) : kDays, &why);

    if (!currentValidity)
    {
        return bad(why);
    }

    const int kept = currentEditor->keepReleasesOf(request->account(), m_from.releases);
    std::vector<Renewal> waiting{ *request }; // and what waits beside it: another key in its name is a rival

    for (const Renewal& r : m_from.requests)
    {
        if (r.fingerprint() != request->fingerprint())
        {
            waiting.push_back(r);
        }
    }

    if (ReadOut::needed(Renewal::states(waiting, currentEditor->file()).front()))
    {
        if (why = unproven(*request); !why.empty())
        {
            return fail(why);
        }
    }

    if (why = request->provenBy(currentEditor->file()) ? currentEditor->renew(*request, *currentValidity)
                                                       : currentEditor->renew(request->request(), *currentValidity);
        !why.empty())
    {
        return fail(why);
    }

    return save(*currentEditor, request->account() + " has a new certificate, until " + day(currentValidity->until) +
                                    ". The one before counts until it ends or you drop it" +
                                    (kept ? "; " + std::to_string(kept) + " release(s) stay good after that" : ""));
}
