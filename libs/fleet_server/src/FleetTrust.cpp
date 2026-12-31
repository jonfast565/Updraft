#include "FleetTrust.h"

#include "updraft/base/Fs.h"
#include "updraft/certs/Certificate.h"
#include "updraft/model/RootChain.h"
#include "updraft/model/Signatures.h"

using updraft::Trust;
using updraft::TrustFile;
using updraft::base::Fs;
using updraft::certs::Certificate;

namespace
{

constexpr std::int64_t kMaxPem = 64 * 1024;

}

bool FleetTrust::start(const Options& o, std::string* err)
{
    if (o.rootFile.empty())
    {
        return true;
    }

    const auto pem = Fs::readFile(o.rootFile, kMaxPem);
    std::string why = "it can't be read";
    const auto root = pem ? Certificate::parseRoot(*pem, &why) : std::nullopt;

    if (!root)
    {
        *err = "--root " + o.rootFile + " is not a root certificate: " + why;

        return false;
    }

    m_file = o.trustFile;
    m_trust = Certificate::trustIn(*root);
    m_root = *root;
    now();
    return true;
}

const Trust& FleetTrust::now()
{
    if (!hasRoot() || m_file.empty())
    {
        return m_trust;
    }

    const auto json = Fs::readFile(m_file, TrustFile::kMaxBytes);
    const auto sig = Fs::readFile(m_file + ".sig", updraft::Signatures::kMaxBytes);

    m_problem.clear();

    if (!json || !sig)
    {
        return m_trust;
    }

    const auto roots = m_trust.rootSigned(*json, *sig)
                           ? std::nullopt
                           : Fs::readFile(updraft::RootChain::beside(m_file), updraft::RootChain::kMaxBytes);

    m_trust.take(*json, *sig, &m_problem, roots.value_or(std::string()));
    return m_trust;
}

std::vector<Certificate> FleetTrust::roots()
{
    std::vector<Certificate> all;

    if (!m_root)
    {
        return all;
    }

    all.push_back(*m_root);

    const std::string moved = now().movedTo();
    const auto text =
        moved.empty() ? std::nullopt : Fs::readFile(updraft::RootChain::beside(m_file), updraft::RootChain::kMaxBytes);
    const auto chain = text ? updraft::RootChain::parse(*text, nullptr) : std::nullopt;

    if (!chain)
    {
        return all;
    }

    for (const updraft::RootChain::Step* s : chain->after(m_root->key()))
    {
        // up to the one it moved to, whose signatures were checked then
        if (auto certificate = Certificate::parse(s->certificate, nullptr))
        {
            all.push_back(std::move(*certificate));
        }

        if (s->certificate == moved)
        {
            break;
        }
    }

    return all;
}

Trust::Verdict FleetTrust::approversOf(const updraft::fleet::CommandEnvelope& e, updraft::base::TimePoint when)
{
    auto approvers = now().approversOf(updraft::DocumentKind::Command, e.payload, e.signatures, when);

    if (approvers.ok() && approvers.approvers.size() != e.signatures.size())
    {
        approvers.error = "one of its signatures is not genuine, or two are one account's";
    }

    return approvers;
}
