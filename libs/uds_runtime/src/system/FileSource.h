// +--------------------------------------------------------------------------------------------------+
// | File:        FileSource.h                                                                        |
// | Description: A file read from start to end.                                                      |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once

#include <cstddef>
#include <string>

namespace updraft::uds
{

// A file read from start to end. A reader in an administrator's process takes no link somebody else can change.
class FileSource
{
public:
    FileSource() = default;
    FileSource(const FileSource&) = delete;
    FileSource& operator=(const FileSource&) = delete;
    virtual ~FileSource() = default;

    virtual std::ptrdiff_t read(char* to, std::size_t size) = 0; // -1: it failed

    const std::string& why() const { return m_why; } // "" when it is open

    // Asked of what is already open, so nothing can be swapped after the answer. "" = nobody but root made it.
    std::string doubtAbout(const std::string& path) const;

protected:
    virtual std::string doubted(const std::string& path) const = 0; // the same, once it matters

    void fail(const std::string& why) { m_why = why; }

private:
    std::string m_why;
};

} // namespace updraft::uds
