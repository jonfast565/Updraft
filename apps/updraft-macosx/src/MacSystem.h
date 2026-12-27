// +--------------------------------------------------------------------------------------------------+
// | File:        MacSystem.h                                                                         |
// | Description: What the fleet's settings can keep of an old Mac OS X: files.                       |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/legacy/SystemAccess.h"

#include <string>

namespace updraft::macosx
{

// What the fleet's settings can keep of an old Mac OS X: files. Rights are "mode owner group".
class MacSystem : public legacy::SystemAccess
{
public:
    std::string system() const override { return "macos"; }

    bool guarded(const std::string& path) const override;
    std::string rights(const std::string& path) const override;
    bool setRights(const std::string& path, const std::string& rights) const override;
    bool fits(Readers who, const std::string& rights) const override;
    std::string rightsFor(Readers who, const std::string& rights) const override;

    bool restricts(const std::string&) const override { return true; }

    bool put(const std::string& from, const std::string& to) const override;
};

} // namespace updraft::macosx
