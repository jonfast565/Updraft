#include "updraft/publish/PolicyFile.h"

#include "updraft/base/Crypto.h"
#include "updraft/base/Fs.h"
#include "updraft/base/Sha256.h"

namespace updraft::publish
{

std::optional<PolicyFile> PolicyFile::read(const std::string& file, std::string* why)
{
    const auto json = base::Fs::readFile(file, 16 * 1024 * 1024, why);

    const auto sig = base::Fs::readFile(file + ".sig", 4096, why);
    if (json && sig)
    {
        return PolicyFile{ *json, *sig };
    }

    if (why)
    {
        *why = "can't read " + file + (json ? ".sig" : "") + ": a version rollout edits an existing approved policy";
    }

    return std::nullopt;
}

bool PolicyFile::write(const std::string& file, std::string* why) const
{
    using Access = base::Fs::Access;

    return base::Fs::writeFileAtomic(file, json, Access::KeepOrShared, why) &&
           base::Fs::writeFileAtomic(file + ".sig", signature, Access::KeepOrShared, why);
}

} // namespace updraft::publish
