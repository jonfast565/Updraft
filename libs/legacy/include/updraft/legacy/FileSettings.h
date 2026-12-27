// +--------------------------------------------------------------------------------------------------+
// | File:        FileSettings.h                                                                      |
// | Description: Keeps files as the system settings say on old systems, with a copy of what was      |
// |              there before.                                                                       |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/legacy/Export.h"
#include "updraft/legacy/Host.h"
#include "updraft/legacy/SystemAccess.h"
#include "updraft/model/SystemPart.h"

#include <string>
#include <vector>

namespace updraft::legacy
{

class UPDRAFT_LEGACY_EXPORT FileSettings : public SystemPart
{
public:
    static constexpr std::int64_t kMost = 1 << 20; // of a file that would be replaced

    FileSettings(Host& host, const SystemAccess& access, std::string folder)
        : m_host(host),
          m_access(access),
          m_folder(std::move(folder))
    {}

    Seen look(const SystemItem& item) override;
    Done keep(const SystemItem& item, const base::Json& now) override;
    Done apply(const SystemItem& item, const base::Json& now) override;
    Done restore(const SystemItem& item, const base::Json& before) override;

    bool same(const base::Json& a, const base::Json& b) const override { return a["sha256"] == b["sha256"]; }

    void tidy(const std::vector<base::Json>& kept) override;

private:
    std::string native(const std::string& path) const; // "" when this system can't write that name
    bool updrafts(const std::string& path) const;
    std::string store() const;
    std::string kept(const std::string& sha256) const; // short enough for a disk with names of 8 and 3 letters
    std::optional<std::string> read(const std::string& path) const;
    std::string write(const std::string& path, const std::string& text, const std::string& rights) const;
    std::string putBack(const std::string& path, const base::Json& before) const;
    std::string restart(const std::string& service) const;
    Host& m_host;
    const SystemAccess& m_access;
    std::string m_folder;
};

} // namespace updraft::legacy
