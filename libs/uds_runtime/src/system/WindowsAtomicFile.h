// +--------------------------------------------------------------------------------------------------+
// | File:        WindowsAtomicFile.h                                                                 |
// | Description: Windows: a stream, and the access list before the file gets its name.               |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "../AtomicFile.h"

#include <fstream>
#include <string>
#include <string_view>

namespace updraft::uds
{

// Windows: a stream, and the access list before the file gets its name.
class WindowsAtomicFile : public AtomicFile
{
public:
    explicit WindowsAtomicFile(const std::string& path, Link link = Link::WriteThrough, bool shut = false);
    ~WindowsAtomicFile() override;

    bool replacesReadOnly() const override;
    bool write(std::string_view data) override;
    bool commit() override;

private:
    static bool makeShut(const std::string& file);
    // Those a new file gets there: an empty list of its own, and what its folder hands down.
    static bool takeFoldersRights(const std::string& file);
    static bool giveLabel(const std::string& file, const std::string& sddl);
    void cancel();

    std::ofstream m_out;
};

} // namespace updraft::uds
