#include "FleetTrust.h"

#include "updraft/base/Fs.h"
#include "updraft/certs/Certificate.h"
#include "updraft/model/RootChain.h"

using updraft::Trust;
using updraft::TrustFile;
using updraft::base::Fs;
using updraft::certs::Certificate;

namespace {
constexpr std::int64_t kMaxPem = 64 * 1024;
}

bool FleetTrust::start(const Options &o, std::string *err)
{
    if (o.rootFile.empty()) return true;
    const auto pem = Fs::readFile(o.rootFile, kMaxPem);
    std::string why = "it can't be read";
    const auto root = pem ? Certificate::parseRoot(*pem, &why) : std::nullopt;
    if (!root) { *err = "--root " + o.rootFile + " is not a root certificate: " + why; return false; }
    m_file = o.trustFile;
    m_trust = Certificate::trustIn(*root);
    now();
    return true;
}

const Trust &FleetTrust::now()
{
    if (!hasRoot() || m_file.empty()) return m_trust;
    const auto json = Fs::readFile(m_file, TrustFile::kMaxBytes), sig = Fs::readFile(m_file + ".sig", updraft::Signatures::kMaxBytes);
    m_problem.clear();
    if (!json || !sig) return m_trust;
    const auto roots = m_trust.rootSigned(*json, *sig) ? std::nullopt : Fs::readFile(updraft::RootChain::beside(m_file), updraft::RootChain::kMaxBytes);
    m_trust.take(*json, *sig, &m_problem, roots.value_or(std::string()));
    return m_trust;
}

Trust::Verdict FleetTrust::signersOf(const updraft::fleet::CommandEnvelope &e, updraft::base::TimePoint when)
{
    auto v = now().signersOf(updraft::DocumentKind::Command, e.payload, e.signatures, when);
    if (v.ok() && v.signers.size() != e.signatures.size()) v.error = "one of its signatures is not genuine, or two are one account's";
    return v;
}
