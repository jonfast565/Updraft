#include "updraft/lite/Release.h"

#include "updraft/base/Crypto.h"
#include "updraft/base/Text.h"
#include "updraft/lite/Files.h"
#include "updraft/model/SignedDocument.h"

namespace updraft::lite {

using base::Error;
using Kind = base::Error::Kind;

namespace {
constexpr std::size_t kMaxPolicy = 4 * 1024 * 1024, kMaxManifest = 1024 * 1024, kMaxSignature = 4096;
}

base::Result<std::string> Release::verified(Host &host, const std::string &path, std::size_t max, const std::string &publicKey)
{
    std::string why;
    const auto bytes = Files::read(host, path, max, &why);
    if (!bytes) return Error{Kind::Io, why};
    const auto signature = Files::read(host, path + ".sig", kMaxSignature, &why);
    if (!signature) return Error{Kind::Signature, why};
    const std::string bad = SignedDocument::verify(*bytes, *signature, publicKey);
    if (!bad.empty()) return Error{Kind::Signature, path + ": " + bad};
    return *bytes;
}

base::Result<Release::SignedPolicy> Release::policy(Host &host, const Config &config)
{
    const Paths paths = host.paths();
    std::string path = config.updates;
    for (const std::string &part : base::Text::split(config.policyPath, '/')) path = paths.join(path, part);
    const auto bytes = verified(host, path, kMaxPolicy, config.publicKey);
    if (!bytes) return bytes.error();
    std::string why;
    auto policy = Policy::fromJson(*bytes, &why);
    if (!policy) return Error{Kind::Parse, "The policy is invalid: " + why};
    return SignedPolicy{std::move(*policy), base::Crypto::sha256Hex(*bytes)};
}

std::string Release::folder(const Paths &paths, const Config &config, const Product &product, const base::Version &version)
{
    return paths.join(paths.join(paths.join(config.updates, "releases"), product.name), product.tagPrefix + version.toString());
}

base::Result<Manifest> Release::manifest(Host &host, const Config &config, const Product &product, const base::Version &version)
{
    if (!Paths::validName(product.tagPrefix + version.toString())) return Error{Kind::Parse, "version " + version.toString() + " cannot be a folder name here"};
    const Paths paths = host.paths();
    const auto bytes = verified(host, paths.join(folder(paths, config, product, version), "manifest.json"), kMaxManifest, config.publicKey);
    if (!bytes) return bytes.error();
    std::string why;
    auto m = Manifest::fromJson(*bytes, &why);
    if (!m) return Error{Kind::Parse, why};
    if (m->product != product.name || m->version != version)
        return Error{Kind::Parse, "the manifest describes " + m->product + " " + m->version.toString() + ", not " + product.name + " " + version.toString()};
    return *m;
}

} // namespace updraft::lite
