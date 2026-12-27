#include "SystemWeb.h"

#include <cstdlib>
#include <utility>

#include <CoreServices/CoreServices.h>
#include <SystemConfiguration/SystemConfiguration.h>

namespace updraft::macosx
{

namespace
{

// Something of Core Foundation's, let go with this object.
template <typename T>
class Owned
{
public:
    explicit Owned(T it = nullptr)
        : m_it(it)
    {}

    ~Owned()
    {
        if (m_it)
        {
            CFRelease(m_it);
        }
    }

    Owned(const Owned&) = delete;
    Owned& operator=(const Owned&) = delete;

    T get() const { return m_it; }

    explicit operator bool() const { return m_it != nullptr; }

private:
    T m_it;
};

using Text = Owned<CFStringRef>;

CFStringRef text(const std::string& s)
{
    return CFStringCreateWithCString(nullptr, s.c_str(), kCFStringEncodingUTF8);
}

class Answer : public legacy::Stream
{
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

    ~Answer() override
    {
        if (!m_stream)
        {
            return;
        }

        CFReadStreamUnscheduleFromRunLoop(m_stream.get(), CFRunLoopGetCurrent(), mode());
        CFReadStreamClose(m_stream.get());
    }

    bool ask(legacy::Host::Answer* answer, std::string* why)
    {
        if (!m_stream || !CFReadStreamOpen(m_stream.get()) || !wait())
        {
            *why = failure();
            return false;
        }

        const Owned<CFHTTPMessageRef> head(static_cast<CFHTTPMessageRef>(
            const_cast<void*>(CFReadStreamCopyProperty(m_stream.get(), kCFStreamPropertyHTTPResponseHeader))));

        if (!head)
        {
            *why = failure();
            return false;
        }

        const long code = CFHTTPMessageGetResponseStatusCode(head.get());
        const Text size(CFHTTPMessageCopyHeaderFieldValue(head.get(), CFSTR("Content-Length")));
        char digits[24] = {};
        answer->length = size && CFStringGetCString(size.get(), digits, sizeof digits, kCFStringEncodingASCII)
                             ? std::strtoll(digits, nullptr, 10)
                             : -1;

        if (code == 200)
        {
            return true;
        }

        const Text elsewhere(code / 100 == 3 ? CFHTTPMessageCopyHeaderFieldValue(head.get(), CFSTR("Location"))
                                             : nullptr);
        char address[4097] = {};
        if (elsewhere && CFStringGetCString(elsewhere.get(), address, sizeof address, kCFStringEncodingASCII))
        {
            answer->elsewhere = address;
        }

        *why = code == 404   ? "it does not have that file"
               : code == 407 ? "the proxy asks for a name and password: Settings, Network, Proxy"
               : code / 100 == 3
                   ? "it sends the client elsewhere (" + std::to_string(code) + "): put the final address in source.url"
                   : "it answered " + std::to_string(code);
        return false;
    }

    std::ptrdiff_t read(char* to, std::size_t max) override
    {
        return wait() ? CFReadStreamRead(m_stream.get(), reinterpret_cast<UInt8*>(to), CFIndex(max)) : -1;
    }

    bool write(const char*, std::size_t) override { return false; }

    bool finish() override { return true; }

private:
    static CFStringRef mode() { return CFSTR("UpdraftFetch"); } // of the run loop: nothing else runs in it

    static CFReadStreamRef open(const legacy::Address& file, const std::optional<legacy::Proxy>& own)
    {
        const Text address(text(file.text()));
        const Owned<CFURLRef> url(address ? CFURLCreateWithString(nullptr, address.get(), nullptr) : nullptr);
        const Owned<CFHTTPMessageRef> question(
            url ? CFHTTPMessageCreateRequest(nullptr, CFSTR("GET"), url.get(), kCFHTTPVersion1_1) : nullptr);

        if (!question)
        {
            return nullptr;
        }

        CFHTTPMessageSetHeaderFieldValue(question.get(), CFSTR("User-Agent"), CFSTR("Updraft"));
        CFHTTPMessageSetHeaderFieldValue(question.get(), CFSTR("Accept-Encoding"), CFSTR("identity"));

        if (own && !own->user.empty())
        {
            CFHTTPMessageSetHeaderFieldValue(question.get(), CFSTR("Proxy-Authorization"),
                                             Text(text(own->authorization())).get());
        }

        const CFReadStreamRef stream = CFReadStreamCreateForHTTPRequest(nullptr, question.get());

        if (!stream || legacy::ProxySettings::loopback(file.server()) || (own && own->none()))
        {
            return stream;
        }

        const Owned<CFDictionaryRef> proxies(own ? only(*own) : SCDynamicStoreCopyProxies(nullptr));
        if (proxies)
        {
            CFReadStreamSetProperty(stream, kCFStreamPropertyHTTPProxy, proxies.get());
        }

        return stream;
    }

    static CFDictionaryRef only(const legacy::Proxy& p)
    {
        const Text server(text(p.server));
        const Owned<CFNumberRef> port(CFNumberCreate(nullptr, kCFNumberIntType, &p.port));

        const void* names[] =
        {
            kCFStreamPropertyHTTPProxyHost, kCFStreamPropertyHTTPProxyPort, kCFStreamPropertyHTTPSProxyHost,
            kCFStreamPropertyHTTPSProxyPort
        };

        const void* values[] = { server.get(), port.get(), server.get(), port.get() };
        return CFDictionaryCreate(nullptr, names, values, 4, &kCFTypeDictionaryKeyCallBacks,
                                  &kCFTypeDictionaryValueCallBacks);
    }

    // Until something can be read without waiting, or the answer ended; false when it failed or takes too long.
    bool wait()
    {
        const CFAbsoluteTime limit = CFAbsoluteTimeGetCurrent() + m_patience;
        while (!CFReadStreamHasBytesAvailable(m_stream.get()))
        {
            const CFStreamStatus s = CFReadStreamGetStatus(m_stream.get());

            if (s == kCFStreamStatusAtEnd)
            {
                return true;
            }

            if (s == kCFStreamStatusError || s == kCFStreamStatusClosed)
            {
                return false;
            }

            if (CFAbsoluteTimeGetCurrent() > limit)
            {
                m_late = true;
                return false;
            }

            CFRunLoopRunInMode(mode(), 0.25, true);
        }

        return true;
    }

    std::string failure()
    {
        if (!m_stream)
        {
            return "this Mac could not ask for it";
        }

        if (m_late)
        {
            return "no answer";
        }

        UInt8 none = 0;
        CFReadStreamRead(m_stream.get(), &none, 1); // newer systems tell what went wrong only to a read
        const CFStreamError e = CFReadStreamGetError(m_stream.get());

        if (e.domain == kCFStreamErrorDomainNetDB)
        {
            return "that name is not known";
        }

        if (e.domain == kCFStreamErrorDomainSSL)
        {
            return "this Mac does not trust its certificate, or cannot speak its kind of https (" +
                   std::to_string(e.error) + ")";
        }

        constexpr int kLost = -4; // what newer systems make of a refusal, too
        const bool refused = e.domain == kCFStreamErrorDomainPOSIX && e.error == ECONNREFUSED;
        if (refused || (e.domain == kCFStreamErrorDomainHTTP && e.error == kLost))
        {
            return "no connection on port " + std::to_string(m_file.port());
        }

        return "the connection failed (" + std::to_string(e.domain) + ", " + std::to_string(e.error) + ")";
    }

    legacy::Address m_file;
    int m_patience;
    bool m_late = false;
    Owned<CFReadStreamRef> m_stream;
};

} // namespace

std::unique_ptr<legacy::Stream> SystemWeb::fetch(const legacy::Address& file, const std::optional<legacy::Proxy>& own,
                                                 int patience, legacy::Host::Answer* answer, std::string* why)
{
    if (own && !own->user.empty() && file.kind() == legacy::Address::Kind::Https)
    { // it would be told to the server too
        *why = "a proxy with a password cannot be used for https on this Mac";
        return nullptr;
    }

    auto s = std::make_unique<Answer>(file, own, patience);
    return s->ask(answer, why) ? std::move(s) : nullptr;
}

} // namespace updraft::macosx
