// +--------------------------------------------------------------------------------------------------+
// | File:        WinSystem.h                                                                         |
// | Description: What the fleet's settings can keep of Windows itself: files, the registry, and from |
// |              NT on services.                                                                     |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/legacy/SystemAccess.h"
#include "WinRegistry.h"

#include <string>

namespace updraft::win9x
{

// What the fleet's settings can keep of Windows itself: files, the registry, and from NT on services.
class WinSystem : public legacy::SystemAccess
{
public:
    std::string system() const override { return "windows"; }

    std::string real(const std::string& path) const override;
    bool guarded(const std::string& path) const override;
    std::string
    rights(const std::string& path) const override; // four bytes of attributes, then NT's security descriptor
    bool setRights(const std::string& path, const std::string& rights) const override;
    bool fits(Readers who, const std::string& rights) const override;
    std::string rightsFor(Readers who, const std::string& rights) const override;
    bool restricts(const std::string& path) const override;
    bool put(const std::string& from, const std::string& to) const override;

    legacy::Registry* registry() const override { return &m_registry; }

    bool services() const override;
    Service service(const std::string& name) const override;
    std::string setStart(const std::string& name, int start) const override;
    std::string run(const std::string& name, bool up) const override;

private:
    static std::string descriptorIn(const std::string& rights);

    mutable WinRegistry m_registry{ true };
};

} // namespace updraft::win9x
