#include "CertStatus.h"

#include "cert/TrustText.h"
#include "updraft/base/Fs.h"
#include "updraft/certs/ReadOut.h"
#include "updraft/fleet/TrustReach.h"
#include "updraft/keys/State.h"

#include <map>
#include <string>
#include <vector>

using namespace updraft;
using base::Fs;
using certs::ReadOut;
using certs::Renewal;

int CertStatus::run() const
{
    std::string why;
    const auto content = m_place.read(&why);

    if (!content)
    {
        return fail(why);
    }

    if (m_p.isSet("out"))
    {
        if (!Fs::writeFileAtomic(m_p.value("out"), content->toJson().dump() + "\n", Fs::Access::KeepOrShared, &why))
        {
            return fail(why);
        }

        m_w.out << "wrote " << m_p.value("out")
                << ". It holds no secret. Where the root is: updraftctl cert renew --round " << m_p.value("out")
                << " --out answer.json --root root.pem --root-key root.key\n";
        return kOk;
    }

    const auto file = TrustFile::parse(content->json, &why);

    if (!content->json.empty() && !file)
    {
        return fail("the trust file there can't be read: " + why);
    }

    if (file)
    {
        TrustText::print(*file, m_w.out);
    }
    else
    {
        m_w.out << "no trust file yet\n";
    }

    if (file && m_place.onServer())
    {
        printReach(file->serial);
    }

    printWaiting(content->requests, file.value_or(TrustFile()));
    return kOk;
}

// The requests for certificates, and what each of them needs.
void CertStatus::printWaiting(const std::vector<Renewal>& requests, const TrustFile& file) const
{
    static const std::map<Renewal::State, std::string> kSay
    {
        {
            Renewal::State::Ready,
            "proven, `cert renew` takes it"
        },
        {
            Renewal::State::Granted,
            "granted"
        },
        {
            Renewal::State::Alone,
            "proven, of automation: `cert renew` with its key, if it is still needed"
        },
        {
            Renewal::State::NewAccount,
            "a new account: have its owner read out the fingerprint, then `cert issue` with --fingerprint"
        },
        {
            Renewal::State::NoProof,
            "NOT proven: have its owner read out the fingerprint, then `cert renew` with --fingerprint"
        },
        {
            Renewal::State::Rival,
            "ANOTHER KEY is asked for in the same name, and one may be a thief's: have its owner read out the fingerprint, then `cert renew` or `cert issue` with --fingerprint"
        }
    };

    const auto states = Renewal::states(requests, file);
    for (std::size_t i = 0; i < states.size(); ++i)
    {
        m_w.out << "  waits: " << requests[i].account() << ", key ending in "
                << ReadOut::tail(requests[i].fingerprint()) << "\n    " << kSay.at(states[i]) << "\n";
    }
}

// Who still has an older one goes on trusting what was revoked since.
void CertStatus::printReach(std::int64_t serial) const
{
    std::string why;
    const auto machines = m_place.machines(&why);

    if (!machines)
    {
        m_w.err << "warning: which machines have it is not known: " << why << "\n";
        return;
    }

    const auto reach = fleet::TrustReach::of(*machines, serial);

    m_w.out << "  " << reach.text() << "\n";

    for (const auto& l : reach.late)
    {
        m_w.out << "    " << l.name << " (" << l.machine << "): " << l.text()
                << (l.lastSeen.empty() ? "" : ", seen " + l.lastSeen) << "\n";
    }
}
