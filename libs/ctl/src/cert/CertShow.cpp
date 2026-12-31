#include "CertShow.h"

#include "cert/TrustText.h"
#include "updraft/base/Fs.h"
#include "updraft/certs/ReadOut.h"
#include "updraft/model/KeyFingerprint.h"

#include <map>
#include <string>

using namespace updraft;
using base::Fs;
using certs::Certificate;
using certs::ReadOut;
using certs::Renewal;

int CertShow::run() const
{
    std::string why;

    if (word(1).empty())
    {
        return bad("show needs a file");
    }

    const auto text = Fs::readFile(word(1), TrustFile::kMaxBytes, &why);

    if (!text)
    {
        return fail(why);
    }

    if (const auto parsed = TrustFile::parse(*text, nullptr))
    {
        TrustText::print(*parsed, m_w.out);
        m_w.out << "(its signature was not checked: updraftctl verify " << word(1) << ")\n";
        return kOk;
    }

    if (const auto renewal = Renewal::parse(*text, nullptr))
    {
        m_w.out << "request of " << renewal->account() << " for a key ending in "
                << ReadOut::tail(renewal->fingerprint()) << (renewal->hasProof() ? ", approved with a key it has" : "")
                << "\n";
        return kOk;
    }

    const auto pem = Certificate::parsePem(*text, &why);

    if (!pem)
    {
        return fail("neither a certificate nor a request nor a trust file: " + why);
    }

    static const std::map<Certificate::Kind, std::string> kKinds
    {
        {
            Certificate::Kind::Root,
            "root"
        },
        {
            Certificate::Kind::Service,
            "service"
        },
        {
            Certificate::Kind::Person,
            "person"
        },
        {
            Certificate::Kind::Machine,
            "machine"
        },
        {
            Certificate::Kind::Automation,
            "automation"
        }
    };

    m_w.out << kKinds.at(pem->kind()) << " certificate of " << pem->name() << ", " << day(pem->from()) << " to "
            << day(pem->until()) << "\nkey " << KeyFingerprint::of(pem->key()) << "\n";

    if (pem->kind() == Certificate::Kind::Root)
    {
        m_w.out << "\"root_certificate\": \"" << pem->text() << "\"\n";
    }

    return kOk;
}
