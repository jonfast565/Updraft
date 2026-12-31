// +--------------------------------------------------------------------------------------------------+
// | File:        OpenFork.h                                                                          |
// | Description: On a classic Mac, an open file fork read or written as a stream, flushed to the     |
// |              disk when finished.                                                                 |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/stuffit/Stream.h"

#include <Files.h>
#include <cstring>

namespace updraft::macos9
{

class OpenFork : public legacy::Stream
{
public:
    OpenFork(short ref, short volume, bool writing)
        : m_ref(ref),
          m_volume(volume),
          m_writing(writing)
    {}

    ~OpenFork() override
    {
        if (m_ref)
        {
            FSClose(m_ref);
        }
    }

    std::ptrdiff_t read(char* to, std::size_t max) override
    {
        long n = long(max);
        const OSErr error = FSRead(m_ref, &n, to);

        return error == noErr || error == eofErr ? n : -1;
    }

    bool write(const char* from, std::size_t count) override
    {
        long n = long(count);

        return FSWrite(m_ref, &n, from) == noErr && n == long(count);
    }

    bool finish() override
    {
        const bool closed = FSClose(m_ref) == noErr;

        m_ref = 0;
        return closed && (!m_writing || FlushVol(nullptr, m_volume) == noErr);
    }

private:
    short m_ref;
    short m_volume;
    bool m_writing;
};

} // namespace updraft::macos9
