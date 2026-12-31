#include "Answer.h"

#include "Owned.h"
#include "updraft/legacy/Address.h"
#include "updraft/legacy/Host.h"

#include <cstdlib>
#include <CoreServices/CoreServices.h>
#include <SystemConfiguration/SystemConfiguration.h>

namespace updraft::macosx
{

Answer::~Answer()
{
    if (!m_stream)
    {
        return;
    }

    CFReadStreamUnscheduleFromRunLoop(m_stream.get(), CFRunLoopGetCurrent(), mode());
    CFReadStreamClose(m_stream.get());
}

bool Answer::ask(legacy::WebAccess::Answer* answer, std::string* why)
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

    const Text elsewhere(code / 100 == 3 ? CFHTTPMessageCopyHeaderFieldValue(head.get(), CFSTR("Location")) : nullptr);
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

CFReadStreamRef Answer::open(const legacy::Address& file, const std::optional<legacy::Proxy>& own)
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

CFDictionaryRef Answer::only(const legacy::Proxy& p)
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

bool Answer::wait()
{
    const CFAbsoluteTime limit = CFAbsoluteTimeGetCurrent() + m_patience;
    while (!CFReadStreamHasBytesAvailable(m_stream.get()))
    {
        const CFStreamStatus status = CFReadStreamGetStatus(m_stream.get());

        if (status == kCFStreamStatusAtEnd)
        {
            return true;
        }

        if (status == kCFStreamStatusError || status == kCFStreamStatusClosed)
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

std::string Answer::failure()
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

    const CFStreamError error = CFReadStreamGetError(m_stream.get());

    if (error.domain == kCFStreamErrorDomainNetDB)
    {
        return "that name is not known";
    }

    if (error.domain == kCFStreamErrorDomainSSL)
    {
        return "this Mac does not trust its certificate, or cannot speak its kind of https (" +
               std::to_string(error.error) + ")";
    }

    constexpr int kLost = -4; // what newer systems make of a refusal, too
    const bool refused = error.domain == kCFStreamErrorDomainPOSIX && error.error == ECONNREFUSED;
    if (refused || (error.domain == kCFStreamErrorDomainHTTP && error.error == kLost))
    {
        return "no connection on port " + std::to_string(m_file.port());
    }

    return "the connection failed (" + std::to_string(error.domain) + ", " + std::to_string(error.error) + ")";
}

} // namespace updraft::macosx
