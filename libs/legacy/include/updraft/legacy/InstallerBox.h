// +--------------------------------------------------------------------------------------------------+
// | File:        InstallerBox.h                                                                      |
// | Description: The packages at the end of an installer's own file, with their SHA-256              |
// |              (tools/oldsystems/box.py puts them there).                                          |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/legacy/Export.h"
#include "updraft/legacy/Host.h"

#include <cstdint>
#include <string>
#include <vector>

namespace updraft::legacy
{

// The packages at the end of an installer's own file, with their SHA-256 (tools/oldsystems/box.py puts them there). It
// guards against a bad disk or half a download, not against an attacker, who could replace the program itself.
class UPDRAFT_LEGACY_EXPORT InstallerBox
{
public:
    InstallerBox(Host& host, std::string file)
        : m_host(host),
          m_file(std::move(file))
    {}

    std::string open(); // "" or why it holds nothing that can be used
    std::string take(const std::string& platform,
                     const std::string& to) const; // copies one out, checked: "" or why not
    bool has(const std::string& platform) const;

    const std::string& version() const { return m_version; }

    static constexpr const char* kDamaged = "This installer is damaged. Copy or download it again.";

private:
    struct Part
    {
        std::string platform; // "" = the program itself
        std::int64_t size = 0;
        std::string sha256;
    };

    static constexpr std::size_t kTail = 4096; // the list is in here
    std::string tail() const;
    bool readList(const std::string& tail);
    bool readPart(Stream& in, const Part& part, Stream* out) const;

    Host& m_host;
    std::string m_file;
    std::string m_version;
    std::vector<Part> m_parts;
};

} // namespace updraft::legacy
