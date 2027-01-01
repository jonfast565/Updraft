#include "updraft/legacy/Release.h"

#include "updraft/base/Text.h"
#include "updraft/legacy/Files.h"
#include "updraft/model/Catalog.h"
#include "updraft/model/RootChain.h"
#include "updraft/model/Signature.h"
#include "updraft/model/Signatures.h"
#include "updraft/model/SoftwareIcon.h"
#include "updraft/model/TrustFile.h"

#include <utility>

namespace updraft::legacy
{

using base::Error;
using Kind = base::Error::Kind;

namespace
{

constexpr std::size_t kMaxPolicy = 4 * 1024 * 1024;
constexpr std::size_t kMaxManifest = 1024 * 1024;

}

base::Result<Release::Signed> Release::read(Host& host, const Address& file, std::size_t max)
{
    std::string why;
    auto bytes = Files::read(host, file, max, &why);

    if (!bytes)
    {
        return Error
        {
            Kind::Io,
            why
        };
    }

    auto signature = Files::read(host, file.beside(".sig"), Signatures::kMaxBytes, &why);

    if (!signature)
    {
        return Error
        {
            Kind::Signature,
            why
        };
    }

    return Signed
    {
        std::move(*bytes),
        std::move(*signature)
    };
}

Address Release::inUpdates(const Config& config, const std::string& path)
{
    Address file = config.updates;

    for (const std::string& part : base::Text::split(path, '/'))
    {
        file = file.under(part);
    }

    return file;
}

base::Result<Release::Signed> Release::trust(Host& host, const Config& config)
{
    return read(host, inUpdates(config, TrustFile::beside(config.policyPath)), TrustFile::kMaxBytes);
}

std::string Release::roots(Host& host, const Config& config)
{
    std::string why;

    return Files::read(host, inUpdates(config, RootChain::beside(config.policyPath)), RootChain::kMaxBytes, &why)
        .value_or(std::string());
}

base::Result<Release::Signed> Release::policy(Host& host, const Config& config)
{
    return read(host, inUpdates(config, config.policyPath), kMaxPolicy);
}

base::Result<Release::Signed> Release::catalogue(Host& host, const Config& config, const Signed& known)
{
    const Address file = inUpdates(config, Catalog::beside(config.policyPath));
    std::string why;
    const auto signature = Files::read(host, file.beside(".sig"), Signatures::kMaxBytes, &why);

    if (!signature)
    {
        return Error
        {
            Kind::NotFound,
            why
        };
    }

    if (!known.bytes.empty() && *signature == known.signature)
    {
        return known;
    }

    auto bytes = Files::read(host, file, Catalog::kMaxBytes, &why);

    if (!bytes)
    {
        return Error
        {
            Kind::Io,
            why
        };
    }

    return Signed
    {
        std::move(*bytes),
        *signature
    };
}

std::string Release::icon(Host& host, const Config& config, const std::string& hash)
{
    const std::string beside = Catalog::beside(config.policyPath);
    std::string why;

    return Files::read(host,
                       inUpdates(config, beside.substr(0, beside.rfind('/') + 1) + SoftwareIcon::place(hash, true)),
                       SoftwareIcon::kPlainBytes, &why)
        .value_or(std::string());
}

Address Release::folder(const Config& config, const Product& product, const base::Version& version)
{
    if (config.releases)
    {
        return config.releases->under(product.tagPrefix + version.toString()); // one folder for all of its products
    }

    return config.updates.under("releases").under(product.name).under(product.tagPrefix + version.toString());
}

base::Result<Manifest> Release::manifest(Host& host, const Config& config, const Product& product,
                                         const base::Version& version, const Check& check)
{
    if (!Paths::validName(product.tagPrefix + version.toString()))
    {
        return Error
        {
            Kind::Parse,
            "version " + version.toString() + " cannot be a folder name here"
        };
    }

    const Address at =
        folder(config, product, version).under(config.releases ? product.name + ".manifest.json" : "manifest.json");
    const auto file = read(host, at, kMaxManifest);

    if (!file)
    {
        return file.error();
    }

    std::string why = check(*file);

    if (!why.empty())
    {
        return Error
        {
            Kind::Signature,
            at.text() + ": " + why
        };
    }

    auto manifest = Manifest::fromJson(file->bytes, &why);

    if (!manifest)
    {
        return Error
        {
            Kind::Parse,
            why
        };
    }

    if (manifest->product != product.name || manifest->version != version)
    {
        return Error
        {
            Kind::Parse,
            "the manifest describes " + manifest->product + " " + manifest->version.toString() +
                ", not " + product.name + " " + version.toString()
        };
    }

    return *manifest;
}

} // namespace updraft::legacy
