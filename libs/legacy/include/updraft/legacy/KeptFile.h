// +--------------------------------------------------------------------------------------------------+
// | File:        KeptFile.h                                                                          |
// | Description: A small record in the client's folder that only the client reads.                   |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2027-01-01                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/base/Json.h"
#include "updraft/legacy/Export.h"
#include "updraft/legacy/Host.h"

#include <string>

namespace updraft::legacy
{

// A small record in the client's folder that only the client reads. What is written is whole, or the one before is.
class UPDRAFT_LEGACY_EXPORT KeptFile
{
public:
    KeptFile(Host& host, std::string folder, std::string name) // `name`: eight letters, for DOS
        : m_host(host),
          m_folder(std::move(folder)),
          m_name(std::move(name))
    {}

    base::Json load() const; // null: there is none, or it is damaged
    bool save(const base::Json& json) const;

private:
    static constexpr std::size_t kMost = 8 * 1024 * 1024;

    std::string path(const char* ending) const { return m_host.paths().join(m_folder, m_name + ending); }

    Host& m_host;
    std::string m_folder;
    std::string m_name;
};

} // namespace updraft::legacy
