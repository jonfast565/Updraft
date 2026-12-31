#include "updraft/base/TrustedPath.h"

#include "system/PathTrust.h"

namespace updraft::base
{

bool TrustedPath::isTrusted(const std::string& path, std::string* why)
{
    return PathTrust::here().isTrusted(path, why);
}

bool TrustedPath::isOwnedByUs(const std::string& path)
{
    return PathTrust::here().isOwnedByUs(path);
}

bool TrustedPath::makePrivateDir(const std::string& dir, int posixMode, std::string* why)
{
    return PathTrust::here().makePrivateDir(dir, posixMode, why);
}

bool TrustedPath::restrictToOwner(const std::string& path, std::string* why)
{
    return PathTrust::here().restrictToOwner(path, why);
}

bool TrustedPath::shareReadOnly(const std::string& path, std::string* why)
{
    return PathTrust::here().shareReadOnly(path, why);
}

bool TrustedPath::isPrivate(const std::string& path)
{
    return PathTrust::here().isPrivate(path);
}

bool TrustedPath::onlyAdministratorsChange(const std::string& path)
{
    return PathTrust::here().onlyAdministratorsChange(path);
}

} // namespace updraft::base
