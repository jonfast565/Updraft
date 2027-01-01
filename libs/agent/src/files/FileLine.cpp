#include "FileLine.h"

#include "updraft/base/Crypto.h"
#include "updraft/base/Json.h"
#include "updraft/files/Parcel.h"

#include <algorithm>
#include <utility>

namespace updraft::agent
{

using base::Json;
using files::Shelf;

namespace
{

constexpr int kTimeoutMs = 60'000;                                     // without a byte
constexpr std::size_t kMost = 64 * files::Parcel::kLocked + 64 * 1024; // of an answer

} // namespace

class FileLine::OneShelf : public Shelf
{
public:
    OneShelf(io::Scheduler& scheduler, std::weak_ptr<FileLine> line, std::string command)
        : m_scheduler(scheduler),
          m_line(std::move(line)),
          m_command(std::move(command))
    {}

    void get(std::uint64_t chunk, std::size_t count, Done done) override
    {
        ask("/get/" + std::to_string(chunk) + "/" + std::to_string(count), {}, true, std::move(done));
    }

    void begin(std::uint64_t size, const std::string& letter, Done done) override
    {
        const Json body = Json().set("size", std::int64_t(size)).set("letter", base::Crypto::toBase64(letter));

        ask("/begin", body.dump(), false, std::move(done));
    }

    void put(std::uint64_t chunk, std::string bytes, Done done) override
    {
        ask("/put/" + std::to_string(chunk), std::move(bytes), false, std::move(done));
    }

private:
    void ask(const std::string& what, std::string body, bool wantsBytes, Done done)
    {
        auto soon = [line = m_line, path = m_command + what, body = std::move(body), wantsBytes,
                     done = std::move(done)]() mutable
        {
            if (const auto self = line.lock())
            {
                self->send(path, std::move(body), wantsBytes, std::move(done));
            }
        };

        m_scheduler.post(std::move(soon));
    }

    io::Scheduler& m_scheduler;
    std::weak_ptr<FileLine> m_line; // only the engine's thread holds it, and only for a moment
    std::string m_command;
};

std::shared_ptr<Shelf> FileLine::shelf(const std::string& command)
{
    return std::make_shared<OneShelf>(m_scheduler, weak_from_this(), command);
}

// A server that doesn't know this machine now may do so again later: that is no answer about the files.
Shelf::Answer FileLine::read(int status, std::string bytes, bool wantsBytes)
{
    if (status == 401 || status == 403)
    {
        return {};
    }

    if (wantsBytes && status == 200)
    {
        return { status, std::move(bytes), 0, {} };
    }

    const Json answer = Json::parse(bytes).value_or(Json());

    return { status, {}, std::uint64_t(std::max<std::int64_t>(0, answer["have"].asInt())), {} };
}

void FileLine::send(const std::string& what, std::string body, bool wantsBytes, Shelf::Done done)
{
    const auto at = m_opt.reportUrl.rfind("/v1/");
    io::HttpRequest request;

    request.method = "POST";
    request.url = m_opt.reportUrl.substr(0, at) + "/v1/files/" + what;
    request.body = std::move(body);
    request.timeoutMs = kTimeoutMs;

    const std::string authorization =
        at == std::string::npos ? "" : m_identity.authorization(request.method, request.url, request.body);

    if (authorization.empty())
    {
        return done({});
    }

    request.setHeader("Content-Type", "application/octet-stream");
    request.setHeader("User-Agent", m_opt.userAgent);
    request.setHeader("Authorization", authorization);

    auto reply = std::make_shared<std::pair<int, std::string>>(0, std::string());
    io::HttpClient::Handlers handlers;

    handlers.onResponse = [reply](const io::HttpResponse& r)
    {
        reply->first = r.status;
        return true;
    };

    handlers.onData = [reply](std::string_view chunk)
    {
        reply->second.append(chunk);
        return reply->second.size() <= kMost;
    };

    handlers.onDone = [reply, wantsBytes, done = std::move(done)](const base::Error* e)
    {
        done(e ? Shelf::Answer{} : read(reply->first, std::move(reply->second), wantsBytes));
    };

    m_http->send(std::move(request), std::move(handlers));
}

} // namespace updraft::agent
