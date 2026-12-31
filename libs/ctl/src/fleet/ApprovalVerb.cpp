#include "ApprovalVerb.h"

#include "SecondApproval.h"
#include "TrustOption.h"

#include <string>
#include <utility>

// Denying needs no trust file: it signs nothing.
int ApprovalVerb::run() const
{
    const std::string& word = m_p.positional()[0];

    if (word == "deny")
    {
        return approval().deny();
    }

    return withTrust(word == "approve" ? &SecondApproval::approve : &SecondApproval::pending);
}

int ApprovalVerb::withTrust(int (SecondApproval::*verb)() const) const
{
    std::string why;
    const auto trust = TrustOption::find(m_p, TrustOption::fromServer(m_p.value("server")), &why);

    return trust ? (approval(*trust).*verb)() : fail(why);
}

SecondApproval ApprovalVerb::approval(updraft::Trust trust) const
{
    const auto& words = m_p.positional();

    return SecondApproval(admin(),
    {
        words.size() > 1 ? words[1] : std::string(), m_p.value("key"), std::move(trust), m_p.isSet("yes"),
        m_p.isSet("json")
    });
}
