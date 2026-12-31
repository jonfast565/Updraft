#include "CertIssue.h"

#include <string>
#include <vector>

using namespace updraft;
using certs::TrustEditor;

int CertIssue::run() const
{
    std::string why;
    const auto request = readRequest(word(1), &why);
    const auto may = request ? rights(&why) : std::vector<std::string>();

    if (m_p.isSet("service") && m_p.isSet("automation"))
    {
        return bad("--service or --automation, not both");
    }

    const auto kind = m_p.isSet("service")      ? Account::Kind::Service
                      : m_p.isSet("automation") ? Account::Kind::Automation
                                                : Account::Kind::Person;
    const auto currentValidity = validity(daysOf(kind), &why);

    if (!request || may.empty() || !currentValidity)
    {
        return bad(why);
    }

    if (why = unproven(*request); !why.empty())
    {
        return fail(why);
    }

    auto currentEditor = editor(&why);

    if (!currentEditor)
    {
        return fail(why);
    }

    const TrustEditor::Entry who
    {
        kind,
        m_p.value("label"),
        may,
        m_p.values("machine")
    };

    if (why = currentEditor->add(request->request(), who, *currentValidity); !why.empty())
    {
        return fail(why);
    }

    return save(*currentEditor,
                "issued a certificate to " + request->account() + ", until " + day(currentValidity->until));
}
