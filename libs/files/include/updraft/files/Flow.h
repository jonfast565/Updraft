// +--------------------------------------------------------------------------------------------------+
// | File:        Flow.h                                                                              |
// | Description: How much may be on its way at once.                                                 |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/files/Export.h"

#include <cstdint>

namespace updraft::files
{

// How much may be on its way at once. It grows while the other side answers quickly and shrinks when it doesn't: the
// relay between the two holds only so much, and a question must not wait behind megabytes.
class UPDRAFT_FILES_EXPORT Flow
{
public:
    static constexpr std::uint64_t kLeast = 128 * 1024;
    static constexpr std::uint64_t kFirst = 256 * 1024;
    static constexpr std::uint64_t kMost = 2 * 1024 * 1024;

    bool room() const { return m_sent - m_acked < m_window; }

    void sent(std::uint64_t bytes, std::uint64_t ms);
    bool acked(std::uint64_t total, std::uint64_t ms); // false: that much was never sent

private:
    std::uint64_t m_window = kFirst;
    std::uint64_t m_sent = 0;
    std::uint64_t m_acked = 0;
    // one message is timed at a time: until `m_mark` is acknowledged
    std::uint64_t m_mark = 0;
    std::uint64_t m_since = 0;
    bool m_full = false; // and the window was used up meanwhile
};

} // namespace updraft::files
