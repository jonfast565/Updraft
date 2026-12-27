#include "updraft/agent/ProxmoxApi.h"

#include "updraft/base/Text.h"
#include "updraft/base/Url.h"
#include "updraft/io/EventLoop.h"
#include "updraft/io_curl/CurlHttpClient.h"

#include <algorithm>
#include <memory>

namespace updraft::agent
{

using base::Json;
using base::Text;
using base::Url;

namespace
{

constexpr int kQuietMs = 60 * 1000;

bool wordOf(std::string_view s, std::size_t max, std::string_view also)
{
    return !s.empty() && s.size() <= max &&
           std::all_of(s.begin(), s.end(),
                       [&](char c)
                       {
                           return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') ||
                                  also.find(c) != std::string_view::npos;
                       });
}

// Proxmox's own words: "message", and for a parameter it refused, "errors": {"name": "why"}.
std::string saidBy(const Json& answer)
{
    std::string said = Text::trimmed(answer["message"].asString());

    for (const auto& [name, why] : answer["errors"].object())
    {
        said += (said.empty() ? "" : "; ") + name + ": " + Text::trimmed(why.asString());
    }

    std::replace_if(
        said.begin(), said.end(),
        [](char c)
        {
            return static_cast<unsigned char>(c) < 0x20;
        },
        ' ');
    return Text::leftUtf16(said, 300);
}

bool inWord(char c)
{
    return wordOf(std::string_view(&c, 1), 1, "-_");
}

// What a call is about, without the node or a task's id: "/nodes/pve/qemu/105/config" -> "config".
std::string subject(const std::string& path)
{
    if (Text::contains(path, "/tasks/"))
    {
        return "task";
    }

    const std::string last = path.substr(path.find_last_of('/') + 1);
    return last.find_first_not_of("0123456789") == std::string::npos ? "VM " + last : last;
}

// One request on a loop of its own: there are few calls, and nothing is shared between threads.
class Exchange
{
public:
    explicit Exchange(const std::string& caFile)
        : m_http(m_loop)
    {
        if (!caFile.empty())
        {
            m_http.setCaFile(caFile);
        }
    }

    ProxmoxApi::Answer run(io::HttpRequest request)
    {
        io::HttpClient::Handlers h;
        h.onResponse = [this](const io::HttpResponse& head)
        {
            m_status = head.status;
            return true;
        };

        h.onData = [this](std::string_view chunk)
        {
            return take(chunk);
        };

        h.onDone = [this](const base::Error* e)
        {
            done(e != nullptr);
        };

        m_call = m_http.send(std::move(request), std::move(h));

        if (!m_finished)
        {
            m_loop.run();
        }

        if (!m_failed)
        {
            return { m_status, std::move(m_body), {} };
        }

        return
        {
            0,
            {},
            m_call && m_call->insecure()   ? "the server's certificate is not trusted (vms.proxmox.ca_file)"
            : m_call && m_call->timedOut() ? "the server did not answer in time"
                                           : "no connection to the server, or it broke off"
        };
    }

private:
    bool take(std::string_view chunk)
    {
        if (m_body.size() + chunk.size() > ProxmoxApi::kMaxAnswer)
        {
            return false;
        }

        m_body.append(chunk);
        return true;
    }

    void done(bool failed)
    {
        m_failed = failed;
        m_finished = true;
        m_loop.stop();
    }

    io::EventLoop m_loop;
    io::CurlHttpClient m_http;
    std::shared_ptr<io::HttpCall> m_call;
    std::string m_body;
    int m_status = 0;
    bool m_finished = false, m_failed = false;
};

} // namespace

bool ProxmoxApi::validId(std::string_view id)
{
    return wordOf(id, 64, "-_.") && id.front() != '-' && id.front() != '.';
}

bool ProxmoxApi::validToken(std::string_view token)
{
    const std::size_t at = token.find('@'), bang = token.find('!'), equals = token.find('=');

    if (at == std::string_view::npos || bang == std::string_view::npos || equals == std::string_view::npos ||
        at > bang || bang > equals)
    {
        return false;
    }

    return wordOf(token.substr(0, at), 64, "-_.+") && wordOf(token.substr(at + 1, bang - at - 1), 32, "-_.") &&
           wordOf(token.substr(bang + 1, equals - bang - 1), 64, "-_.") && wordOf(token.substr(equals + 1), 128, "-");
}

std::string ProxmoxApi::encode(const Form& form)
{
    std::string out;

    for (const auto& [name, value] : form)
    {
        out += (out.empty() ? "" : "&") + Url::percentEncode(name) + "=" + Url::percentEncode(value);
    }

    return out;
}

ProxmoxApi::Reply ProxmoxApi::read(const std::string& what, const Answer& a)
{
    if (a.status == 0)
    {
        return { 0, {}, what + ": " + (a.error.empty() ? "no answer" : a.error) };
    }

    const auto json = Json::parse(a.body);
    const bool object = json && json->isObject();

    if (a.status < 200 || a.status > 299)
    {
        const std::string said = object ? saidBy(*json) : std::string();
        return { a.status, {}, what + ": HTTP " + std::to_string(a.status) + (said.empty() ? "" : " (" + said + ")") };
    }

    if (!object || !json->contains("data"))
    {
        return { a.status, {}, what + ": the answer is not Proxmox's" };
    }

    return { a.status, (*json)["data"], {} };
}

std::string ProxmoxApi::withoutWord(const std::string& text, const std::string& word)
{
    if (word.empty())
    {
        return text;
    }

    std::string out;
    std::size_t from = 0;

    for (std::size_t at = text.find(word); at != std::string::npos; at = text.find(word, from))
    {
        const std::size_t end = at + word.size();
        const bool whole = (at == 0 || !inWord(text[at - 1])) && (end == text.size() || !inWord(text[end]));
        out += text.substr(from, at - from) + (whole ? "the node" : word);
        from = end;
    }

    return out + text.substr(from);
}

ProxmoxApi::Reply ProxmoxApi::call(const std::string& method, const std::string& path, const Form& form) const
{
    Reply r = read("Proxmox " + method + " " + subject(path), m_send(method, path, form));

    if (path.starts_with("/nodes/"))
    {
        r.error = withoutWord(r.error, path.substr(7, path.find('/', 7) - 7));
    }

    return r;
}

ProxmoxApi::Send ProxmoxApi::overHttps(const AgentConfig::Vms::Proxmox& server)
{
    return [server](const std::string& method, const std::string& path, const Form& form)
    {
        io::HttpRequest r;
        r.method = method;
        r.url = server.url + "/api2/json" + path;
        r.timeoutMs = kQuietMs;
        r.direct = true;
        r.setHeader("Authorization", "PVEAPIToken=" + server.token);

        if (method == "POST" || method == "PUT")
        {
            r.body = encode(form);
            r.setHeader("Content-Type", "application/x-www-form-urlencoded");
        }
        else if (!form.empty())
        {
            r.url += "?" + encode(form);
        }

        return Exchange(server.caFile).run(std::move(r));
    };
}

} // namespace updraft::agent
