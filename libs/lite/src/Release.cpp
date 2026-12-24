#include "updraft/lite/Release.h"

#include "updraft/base/Crypto.h"
#include "updraft/base/Text.h"
#include "updraft/lite/Files.h"

namespace updraft::lite {

using base::Error;
using Kind = base::Error::Kind;

namespace {
constexpr std::size_t kMaxPolicy = 4 * 1024 * 1024, kMaxManifest = 1024 * 1024, kMaxSignature = 4096;
}

base::Result<std::string> Release::verified(Host &host, const Address &file, std::size_t max, const TrustedKeys &keys, Verify verify)
{
    std::string why;
    const auto bytes = Files::read(host, file, max, &why);
    if (!bytes) return Error{Kind::Io, why};
    const auto signature = Files::read(host, file.beside(".sig"), kMaxSignature, &why);
    if (!signature) return Error{Kind::Signature, why};
    const std::string bad = (keys.*verify)(*bytes, *signature);
    if (!bad.empty()) return Error{Kind::Signature, file.text() + ": " + bad};
    return *bytes;
}

Address Release::inUpdates(const Config &config, const std::string &path)
{
    Address file = config.updates;
    for (const std::string &part : base::Text::split(path, '/')) file = file.under(part);
    return file;
}

std::optional<std::string> Release::keys(Host &host, const Config &config, std::string *why)
{
    return Files::read(host, inUpdates(config, KeyFile::beside(config.policyPath)), KeyFile::kMaxBytes, why);
}

base::Result<Release::SignedPolicy> Release::policy(Host &host, const Config &config, const TrustedKeys &keys)
{
    const auto bytes = verified(host, inUpdates(config, config.policyPath), kMaxPolicy, keys, &TrustedKeys::verify);
    if (!bytes) return bytes.error();
    std::string why;
    auto policy = Policy::fromJson(*bytes, &why);
    if (!policy) return Error{Kind::Parse, "The policy is invalid: " + why};
    return SignedPolicy{std::move(*policy), base::Crypto::sha256Hex(*bytes)};
}

Address Release::folder(const Config &config, const Product &product, const base::Version &version)
{
    return config.updates.under("releases").under(product.name).under(product.tagPrefix + version.toString());
}

base::Result<Manifest> Release::manifest(Host &host, const Config &config, const TrustedKeys &keys, const Product &product, const base::Version &version)
{
    if (!Paths::validName(product.tagPrefix + version.toString())) return Error{Kind::Parse, "version " + version.toString() + " cannot be a folder name here"};
    const auto bytes = verified(host, folder(config, product, version).under("manifest.json"), kMaxManifest, keys, &TrustedKeys::verifyManifest);
    if (!bytes) return bytes.error();
    std::string why;
    auto m = Manifest::fromJson(*bytes, &why);
    if (!m) return Error{Kind::Parse, why};
    if (m->product != product.name || m->version != version)
        return Error{Kind::Parse, "the manifest describes " + m->product + " " + m->version.toString() + ", not " + product.name + " " + version.toString()};
    return *m;
}

} // namespace updraft::lite
