#include "NewFile.h"

#include <windows.h>

namespace updraft::plain_setup
{

bool NewFile::close()
{
    if (m_file == INVALID_HANDLE_VALUE)
    {
        return true;
    }

    const bool isFlushed = FlushFileBuffers(m_file) != 0;
    const bool isClosed = CloseHandle(m_file) != 0;

    m_file = INVALID_HANDLE_VALUE;
    return isFlushed && isClosed;
}

} // namespace updraft::plain_setup
