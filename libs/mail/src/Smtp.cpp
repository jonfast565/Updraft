#include "updraft/mail/Smtp.h"

#include "EndEasy.h"
#include "EndList.h"
#include "EndMime.h"
#include "updraft/io_curl/CurlHttpClient.h"
#include "updraft/model/MailAddress.h"

#include <algorithm>
#include <curl/curl.h>
#include <memory>
#include <string_view>

namespace updraft::mail
{

namespace
{

using List = std::unique_ptr<curl_slist, EndList>;

List listOf(const std::vector<std::string>& lines)
{
    curl_slist* all = nullptr;

    for (const std::string& l : lines)
    {
        all = curl_slist_append(all, l.c_str());
    }

    return List(all);
}

int progress(void* asked, curl_off_t, curl_off_t, curl_off_t, curl_off_t)
{
    return (*static_cast<const std::function<bool()>*>(asked))() ? 1 : 0;
}

std::string inWords(CURLcode code, const char* detail, long answer)
{
    switch (code)
    {
    case CURLE_COULDNT_RESOLVE_HOST:
        return "The mail server's name was not found";
    case CURLE_COULDNT_CONNECT:
        return "The mail server does not answer";
    case CURLE_OPERATION_TIMEDOUT:
        return "The mail server took too long";
    case CURLE_USE_SSL_FAILED:
        return "The mail server offers no encryption on this port";
    case CURLE_PEER_FAILED_VERIFICATION:
        return "The mail server's certificate is not trusted here";
    case CURLE_LOGIN_DENIED:
        return "The mail server refused the user name or password";
    case CURLE_ABORTED_BY_CALLBACK:
        return "stopped";
    default:
        break;
    }

    const std::string said = detail[0] ? detail : curl_easy_strerror(code);
    return "The mail server did not take it" + (answer > 0 ? " (" + std::to_string(answer) + ")" : std::string()) +
           ": " + said;
}

}

std::size_t Smtp::ignore(char*, std::size_t size, std::size_t n, void*)
{
    return size * n;
}

bool Smtp::available()
{
    (void)io::CurlHttpClient::tlsBackend(); // sets libcurl up, once, as for everything else in this process

    for (const char* const* p = curl_version_info(CURLVERSION_NOW)->protocols; *p; ++p)
    {
        if (std::string_view(*p) == "smtps")
        {
            return true;
        }
    }

    return false;
}

std::string Smtp::problem(const Server& s)
{
    if (std::string why = MailAddress::hostProblem(s.host); !why.empty())
    {
        return why;
    }

    if (s.port < 1 || s.port > 65535)
    {
        return "The port is a number from 1 to 65535";
    }

    if (s.security == Security::None && !MailAddress::thisComputer(s.host))
    {
        return "Without encryption only to this computer";
    }

    return available() ? std::string() : "This server was built without mail";
}

std::string Smtp::send(const Server& s, const Message& m, const std::function<bool()>& cancelled)
{
    if (std::string why = problem(s); !why.empty())
    {
        return why;
    }

    if (!MailAddress::valid(m.from) || m.to.empty() || !std::ranges::all_of(m.to, &MailAddress::valid))
    {
        return "An address is not valid";
    }

    const std::unique_ptr<CURL, EndEasy> easy(curl_easy_init());
    CURL* currentEasy = easy.get();

    if (!currentEasy)
    {
        return "no memory";
    }

    char detail[CURL_ERROR_SIZE] = {};
    const bool six = s.host.find(':') != std::string::npos;
    const std::string url = std::string(s.security == Security::Tls ? "smtps://" : "smtp://") +
                            (six ? "[" + s.host + "]" : s.host) + ":" + std::to_string(s.port);
    curl_easy_setopt(currentEasy, CURLOPT_URL, url.c_str());
#if LIBCURL_VERSION_NUM >= 0x075500
    curl_easy_setopt(currentEasy, CURLOPT_PROTOCOLS_STR, "smtp,smtps");
#else
    curl_easy_setopt(currentEasy, CURLOPT_PROTOCOLS, long(CURLPROTO_SMTP | CURLPROTO_SMTPS));
#endif
    curl_easy_setopt(currentEasy, CURLOPT_USE_SSL,
                     long(s.security == Security::None ? CURLUSESSL_NONE : CURLUSESSL_ALL));
#ifdef _WIN32
    curl_easy_setopt(currentEasy, CURLOPT_SSL_OPTIONS,
                     long(CURLSSLOPT_NATIVE_CA | CURLSSLOPT_REVOKE_BEST_EFFORT)); // as CurlHttpClient
#endif

    if (!s.caFile.empty())
    {
        curl_easy_setopt(currentEasy, CURLOPT_CAINFO, s.caFile.c_str());
    }

    curl_easy_setopt(currentEasy, CURLOPT_PROXY, ""); // a web proxy does not carry mail
    curl_easy_setopt(currentEasy, CURLOPT_NOSIGNAL, 1L);
    curl_easy_setopt(currentEasy, CURLOPT_ERRORBUFFER, detail);
    curl_easy_setopt(currentEasy, CURLOPT_WRITEFUNCTION, &ignore);
    curl_easy_setopt(currentEasy, CURLOPT_TIMEOUT_MS, long(s.timeout.count()));
    curl_easy_setopt(currentEasy, CURLOPT_CONNECTTIMEOUT_MS,
                     long(std::min(s.timeout, std::chrono::milliseconds(20000)).count()));

    if (!s.user.empty())
    {
        curl_easy_setopt(currentEasy, CURLOPT_USERNAME, s.user.c_str());
        curl_easy_setopt(currentEasy, CURLOPT_PASSWORD, s.password.c_str());
    }

    if (cancelled)
    {
        curl_easy_setopt(currentEasy, CURLOPT_NOPROGRESS, 0L);
        curl_easy_setopt(currentEasy, CURLOPT_XFERINFOFUNCTION, &progress);
        curl_easy_setopt(currentEasy, CURLOPT_XFERINFODATA, &cancelled);
    }

    const List to = listOf(m.to);
    const List headers = listOf(m.headers());
    curl_easy_setopt(currentEasy, CURLOPT_MAIL_FROM, m.from.c_str());
    curl_easy_setopt(currentEasy, CURLOPT_MAIL_RCPT, to.get());
    curl_easy_setopt(currentEasy, CURLOPT_HTTPHEADER, headers.get());
    const std::unique_ptr<curl_mime, EndMime> mime(curl_mime_init(currentEasy));
    curl_mimepart* part = curl_mime_addpart(mime.get());
    curl_mime_data(part, m.text.data(), m.text.size());
    curl_mime_type(part, "text/plain; charset=utf-8");
    curl_mime_encoder(part, "base64"); // no line is too long or starts with a dot
    curl_easy_setopt(currentEasy, CURLOPT_MIMEPOST, mime.get());
    const CURLcode code = curl_easy_perform(currentEasy);

    if (code == CURLE_OK)
    {
        return {};
    }

    long answer = 0;
    curl_easy_getinfo(currentEasy, CURLINFO_RESPONSE_CODE, &answer);
    return inWords(code, detail, answer);
}

} // namespace updraft::mail
