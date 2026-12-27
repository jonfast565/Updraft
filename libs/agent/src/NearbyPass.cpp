#include "updraft/agent/NearbyPass.h"

#include "updraft/base/Crypto.h"
#include "updraft/base/Text.h"
#include "updraft/base/TextCodec.h"
#include "updraft/certs/Certificate.h"
#include "updraft/model/Signatures.h"

#include <algorithm>

namespace updraft::agent
{

using base::Base64Url;
using certs::Certificate;

namespace
{

constexpr std::string_view kScheme = "Updraft-Nearby ";

std::int64_t secondsOf(base::TimePoint t)
{
    return std::chrono::duration_cast<std::chrono::seconds>(t.time_since_epoch()).count();
}

} // namespace

std::string NearbyPass::signedText(std::string_view path, std::string_view seconds)
{
    return std::string(path) + "\n" + std::string(seconds);
}

std::string NearbyPass::header(std::string_view certificate, std::string_view path, base::TimePoint now,
                               const Sign& sign)
{
    const std::string at = std::to_string(secondsOf(now)),
                      signature = certificate.empty() ? std::string() : sign(signedText(path, at));
    return signature.empty()
               ? std::string()
               : std::string(kScheme) + Base64Url::encode(certificate) + "." + at + "." + Base64Url::encode(signature);
}

bool NearbyPass::issuedHere(std::string_view certificate, const TrustFile& fleet, base::TimePoint now, std::string* key)
{
    const auto c = Certificate::parse(certificate, nullptr);

    if (!c || c->kind() != Certificate::Kind::Machine || now < c->from() || now >= c->until())
    {
        return false;
    }

    const auto issued = [&](const AccountCertificate& listed)
    {
        const auto server = listed.valid(now) ? Certificate::parse(listed.x509, nullptr) : std::nullopt;
        return server && server->canIssue() && c->issuedBy(*server);
    };

    *key = c->key();
    return std::any_of(fleet.accounts.begin(), fleet.accounts.end(),
                       [&](const Account& a)
                       {
                           return a.kind == Account::Kind::Service && a.covers(c->name()) &&
                                  std::any_of(a.certificates.begin(), a.certificates.end(), issued);
                       });
}

std::string NearbyPass::problem(std::string_view header, std::string_view path, const TrustFile& fleet,
                                base::TimePoint now)
{
    if (!header.starts_with(kScheme) || header.size() > 8192)
    {
        return "it did not say which machine it is";
    }

    const auto parts = base::Text::split(std::string(header.substr(kScheme.size())), '.');
    std::int64_t at = 0;

    if (parts.size() != 3 || !base::Text::toInt64(parts[1], &at))
    {
        return "it did not say which machine it is";
    }

    const auto certificate = Base64Url::decode(parts[0], Certificate::kMaxDer),
               signature = Base64Url::decode(parts[2], base::Crypto::kSignatureBytes);
    std::string key;

    if (!certificate || !signature || !issuedHere(*certificate, fleet, now, &key))
    {
        return "its certificate is not from this fleet";
    }

    if (!Signature{ KeyFingerprint::of(key), *signature }.verify(DocumentKind::Nearby, signedText(path, parts[1]), key))
    {
        return "it does not have the key of its certificate";
    }

    const std::int64_t away = at - secondsOf(now), most = std::chrono::seconds(kGoodFor).count();
    return away > most || away < -most ? "its clock and this one differ" : std::string();
}

} // namespace updraft::agent
