// +--------------------------------------------------------------------------------------------------+
// | File:        LineSplitter.h                                                                      |
// | Description: Complete lines out of a byte stream.                                                |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/ipc/Export.h"

#include <cstddef>
#include <string>
#include <string_view>
#include <vector>

namespace updraft::ipc
{

// Complete lines out of a byte stream.
class UPDRAFT_IPC_EXPORT LineSplitter
{
public:
    // Appends the complete lines (without '\n') to `lines`; false when the peer went past kMaxLine without a newline
    // (the connection should be dropped: nothing more is read from it).
    bool feed(std::string_view bytes, std::vector<std::string>* lines);

    std::size_t buffered() const { return m_buf.size(); }

private:
    std::string m_buf;
};

} // namespace updraft::ipc
