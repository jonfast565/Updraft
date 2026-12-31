// +--------------------------------------------------------------------------------------------------+
// | File:        PosixTrust.h                                                                        |
// | Description: macOS, Linux and Haiku: owner and permission bits.                                  |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "PathTrust.h"

#include <string>

namespace updraft::base
{

// macOS, Linux and Haiku: owner and permission bits.
class PosixTrust : public PathTrust
{
public:
    bool isTrusted(const std::string& path, std::string* why) const override;
    bool isOwnedByUs(const std::string& path) const override;
    bool makePrivateDir(const std::string& dir, int posixMode, std::string* why) const override;
    bool restrictToOwner(const std::string& path, std::string* why) const override;
    bool shareReadOnly(const std::string& path, std::string* why) const override;
    bool isPrivate(const std::string& path) const override;
    bool onlyAdministratorsChange(const std::string& path) const override;

private:
    static std::string octal(unsigned mode);
};

} // namespace updraft::base
