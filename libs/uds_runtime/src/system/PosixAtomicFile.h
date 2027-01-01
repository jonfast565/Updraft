// +--------------------------------------------------------------------------------------------------+
// | File:        PosixAtomicFile.h                                                                   |
// | Description: macOS, Linux and Haiku: through a Place, so every step happens in one open folder.  |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "../AtomicFile.h"
#include "updraft/base/Place.h"

#include <string>
#include <string_view>

namespace updraft::uds
{

// macOS, Linux and Haiku: through a Place, so every step happens in one open folder.
class PosixAtomicFile : public AtomicFile
{
public:
    explicit PosixAtomicFile(const std::string& path, Link link = Link::WriteThrough);
    ~PosixAtomicFile() override;

    bool replacesReadOnly() const override;
    bool write(std::string_view data) override;
    bool commit() override;

private:
    static int umaskMode();
    bool giveRights();
    void cancel();

    base::Place m_at;
    bool m_there = false;
    int m_fd = -1;
};

} // namespace updraft::uds
