// +--------------------------------------------------------------------------------------------------+
// | File:        Answer.h                                                                            |
// | Description: On old Mac OS X, a server's answer to a download read as a stream through           |
// |              CFNetwork, with a time limit.                                                       |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "Owned.h"
#include "updraft/legacy/Address.h"
#include "updraft/legacy/WebAccess.h"

#include <cstdlib>
#include <CoreServices/CoreServices.h>
#include <SystemConfiguration/SystemConfiguration.h>

namespace updraft::macosx
{

class Answer : public legacy::Stream
{
    using Text = Owned<CFStringRef>;

    static CFStringRef text(const std::string& s)
    {
        return CFStringCreateWithCString(nullptr, s.c_str(), kCFStringEncodingUTF8);
    }

public:
    Answer(const legacy::Address& file, const std::optional<legacy::Proxy>& own, int patience)
        : m_file(file),
          m_patience(patience),
          m_stream(open(file, own))
    {
        if (m_stream)
        {
            CFReadStreamScheduleWithRunLoop(m_stream.get(), CFRunLoopGetCurrent(), mode());
        }
    }

    ~Answer() override;

    bool ask(legacy::WebAccess::Answer* answer, std::string* why);

    std::ptrdiff_t read(char* to, std::size_t max) override
    {
        return wait() ? CFReadStreamRead(m_stream.get(), reinterpret_cast<UInt8*>(to), CFIndex(max)) : -1;
    }

    bool write(const char*, std::size_t) override { return false; }

    bool finish() override { return true; }

private:
    static CFStringRef mode() { return CFSTR("UpdraftFetch"); } // of the run loop: nothing else runs in it

    static CFReadStreamRef open(const legacy::Address& file, const std::optional<legacy::Proxy>& own);

    static CFDictionaryRef only(const legacy::Proxy& p);

    // Until something can be read without waiting, or the answer ended; false when it failed or takes too long.
    bool wait();

    std::string failure();

    legacy::Address m_file;
    int m_patience;
    bool m_late = false;
    Owned<CFReadStreamRef> m_stream;
};

} // namespace updraft::macosx
