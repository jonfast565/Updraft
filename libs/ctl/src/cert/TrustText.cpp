#include "TrustText.h"

#include "cert/CertVerb.h"
#include "updraft/base/Text.h"
#include "updraft/base/Time.h"
#include "updraft/model/KeyFingerprint.h"

#include <string>

using namespace updraft;
using base::Text;
using base::Time;

void TrustText::print(const TrustFile& f, std::ostream& out)
{
    out << "trust file " << f.serial << ", issued " << Time::toIso(f.issued) << "\n";

    for (const Account& a : f.accounts)
    {
        out << "  " << a.id << (a.label.empty() ? "" : " (" + a.label + ")") << ", " << Account::kindName(a.kind)
            << ", " << (a.allMachines ? "every machine" : std::to_string(a.machines.size()) + " machine(s)") << "\n"
            << "    may: " << (a.may.empty() ? "nothing" : Text::join(a.may, ", ")) << "\n";

        for (const AccountCertificate& c : a.certificates)
        {
            out << "    key " << KeyFingerprint::shortForm(c.fingerprint()) << ", " << CertVerb::day(c.from) << " to "
                << CertVerb::day(c.until) << (c.until <= Time::now() ? "  ENDED" : "") << "\n";
        }
    }

    if (!f.twoPersonActions.empty())
    {
        out << "  two people approve: " << Text::join(f.twoPersonActions, ", ") << "\n";
    }

    if (!f.revoked.empty())
    {
        out << "  revoked: " << Text::join(f.revoked, ", ") << "\n";
    }
}
