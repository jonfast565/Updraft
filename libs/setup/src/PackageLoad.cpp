#include "PackageLoad.h"

#include "RecordFile.h"
#include "updraft/base/Crypto.h"
#include "updraft/base/Fs.h"
#include "updraft/base/Process.h"
#include "updraft/base/Sha256.h"
#include "updraft/base/Text.h"
#include "updraft/package/Package.h"
#include "updraft/package/PackageSignature.h"
#include "updraft/package/Sfx.h"
#include "updraft/setup/SetupSession.h"

#include <algorithm>
#include <filesystem>
#include <utility>

namespace updraft::setup
{

using namespace uds;
using base::Fs;
using base::Text;
namespace fs = std::filesystem;

bool PackageLoad::run(std::string* err)
{
    const std::string pkgPath = m_work + "/package.upkg";

    RecordFile::remove(pkgPath);

    if (m_progress)
    {
        m_progress(0, "Copying the package");
    }

    if (m_options.package.empty())
    {
        useBundledPackage();
    }

    // stages: copy 0-20%, hash 20-35%, unpack 35-100%
    if (!copyToWork(pkgPath, err) || !checkDigest(pkgPath, err))
    {
        return false;
    }

    // Authenticate before extracting: the archive and compression parsers are attack surface.
    return authenticate(pkgPath, err) && unpack(pkgPath, err);
}

std::function<void(double)> PackageLoad::stage(double from, double to, const std::string& name)
{
    return [this, from, to, name](double fraction)
    {
        if (m_progress)
        {
            m_progress(from + (to - from) * std::clamp(fraction, 0.0, 1.0), name);
        }
    };
}

void PackageLoad::useBundledPackage()
{
    // a macOS setup app (`updraftctl macapp`) carries its package as a resource, inside the signed bundle
    const std::string bundled = SetupSession::bundledPackage();

    if (bundled.empty())
    {
        return;
    }

    m_options.package = bundled;

    if (m_options.signatureFile.empty() && RecordFile::exists(bundled + ".sig"))
    {
        m_options.signatureFile = bundled + ".sig";
    }
}

bool PackageLoad::copyToWork(const std::string& pkgPath, std::string* err)
{
    if (!m_options.package.empty())
    {
        if (RecordFile::stream(m_options.package, pkgPath, nullptr, stage(0, 0.2, "Copying the package")))
        {
            return true;
        }

        *err = "cannot read " + m_options.package;

        return false;
    }

    const auto copied = pkg::Sfx::copyPackage(base::Process::executablePath(), pkgPath);
    if (!copied.ok())
    {
        *err = copied.error().kind == base::Error::Kind::NotFound
                   ? "no package given (use --package FILE) and none is embedded in this installer"
                   : copied.error().message;

        return false;
    }

    return true;
}

bool PackageLoad::checkDigest(const std::string& pkgPath, std::string* err)
{
    base::Sha256 hash;

    if (!RecordFile::stream(pkgPath, {}, &hash, stage(0.2, 0.35, "Checking the package")))
    {
        *err = "cannot read " + pkgPath;

        return false;
    }

    m_package.sha256 = base::Crypto::toHex(hash.finish());

    if (!m_options.expectedSha256.empty() && m_package.sha256 != Text::lowerUnicode(m_options.expectedSha256))
    {
        *err =
            "the package's SHA-256 is " + m_package.sha256 + ", expected " + m_options.expectedSha256 + ": refusing it";

        return false;
    }

    return true;
}

// The trusted manifest hash, else the package signature under the root certificate (none: not checked).
bool PackageLoad::authenticate(const std::string& pkgPath, std::string* err)
{
    m_package.trust.clear();

    if (!SetupOptions::resolveRoot(SetupOptions::builtInRoot(), m_options.root, &m_package.rootKey, err))
    {
        return false;
    }

    if (!m_options.trustedSha256.empty())
    {
        if (m_package.sha256 != Text::lowerUnicode(m_options.trustedSha256))
        {
            *err = "the package's SHA-256 is " + m_package.sha256 + ", but the approved manifest says " +
                   m_options.trustedSha256 + ": refusing it";

            return false;
        }

        m_package.trust = "manifest";
        return true;
    }

    if (m_package.rootKey.empty())
    {
        return true;
    }

    std::string sig;

    if (!m_options.signatureFile.empty() || !m_options.package.empty())
    {
        const std::string sigPath =
            m_options.signatureFile.empty() ? m_options.package + ".sig" : m_options.signatureFile;
        const auto prefix = Fs::readPrefix(sigPath, CarriedProof::kMaxBytes + 1);

        if (!prefix)
        {
            *err = "the package is not approved (no " + sigPath + "): refusing it";

            return false;
        }

        sig = *prefix;
    }
    else
    {
        const auto signature = pkg::Sfx::readSignature(base::Process::executablePath());

        if (!signature.ok())
        {
            *err = signature.error().message;

            return false;
        }

        if (signature->empty())
        {
            *err = "this installer's package is not approved: refusing it";

            return false;
        }

        sig = *signature;
        Fs::writeFileAtomic(pkgPath + ".sig", sig, Fs::Access::Private); // for a wizard that is given the copy
    }

    std::error_code ec;
    const auto size = std::int64_t(fs::file_size(Fs::path(pkgPath), ec));
    const std::string why = pkg::PackageSignature::verify(sig, m_package.sha256, ec ? 0 : size, m_package.rootKey);
    if (!why.empty())
    {
        *err = "package signature: " + why + ": refusing it";

        return false;
    }

    m_package.trust = "signature";
    return true;
}

bool PackageLoad::unpack(const std::string& pkgPath, std::string* err)
{
    const auto report = stage(0.35, 1.0, "Unpacking");

    const auto progress = [&](std::int64_t done, std::int64_t total)
    {
        report(total > 0 ? double(done) / double(total) : 0);
    };

    const auto contents = pkg::Package::extract(pkgPath, m_work + "/pkg", {}, progress);

    if (!contents.ok())
    {
        *err = contents.error().message;

        return false;
    }

    m_package.listing = contents->listing;
    m_package.payloadDir = contents->payloadDir;

    std::string perr;
    const auto program = Program::parse(contents->installScript, &perr);

    if (!program)
    {
        *err = "install script is invalid: " + perr;

        return false;
    }

    m_package.program = *program;

    if (!m_options.allowForeignTarget && m_package.program.target != m_package.listing.info.platform)
    {
        *err =
            "package is for " + m_package.listing.info.platform + " but its script targets " + m_package.program.target;

        return false;
    }

    // keep the uninstall script (if any) so the record can use it
    if (contents->uninstallScript.empty())
    {
        return true;
    }

    if (const auto removal = Program::parse(contents->uninstallScript, &perr))
    {
        m_package.removal = *removal;
    }

    return true;
}

} // namespace updraft::setup
