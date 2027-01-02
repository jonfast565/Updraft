#include "PersonShelf.h"

#include "updraft/base/Json.h"
#include "updraft/files/Parcel.h"
#include "updraft/fleet_client/ServerText.h"
#include "updraft/io/HttpCall.h"
#include "updraft/io/HttpRequest.h"

#include <algorithm>
#include <memory>
#include <utility>

namespace updraft::file_post
{

using base::Json;

namespace
{

constexpr int kTimeoutMs = 60'000;                                     // without a byte
constexpr std::size_t kMost = 64 * files::Parcel::kLocked + 64 * 1024; // of an answer

} // namespace

void PersonShelf::get(std::uint64_t chunk, std::size_t count, Done done)
{
    send("GET", m_path + "/" + std::to_string(chunk) + "/" + std::to_string(count), {}, true, std::move(done));
}

void PersonShelf::begin(std::uint64_t size, const std::string& /*letter*/, Done done)
{
    const Json body = Json().set("name", m_path.substr(1)).set("size", std::int64_t(size));

    send("POST", {}, body.dump(), false, std::move(done));
}

void PersonShelf::put(std::uint64_t chunk, std::string bytes, Done done)
{
    send("PUT", m_path + "/" + std::to_string(chunk), std::move(bytes), false, std::move(done));
}

void PersonShelf::drop(Done done)
{
    send("DELETE", m_path, {}, false, std::move(done));
}

files::Shelf::Answer PersonShelf::read(int status, std::string bytes, bool wantsBytes)
{
    if (wantsBytes && status == 200)
    {
        return { status, std::move(bytes), 0, {} };
    }

    const Json answer = Json::parse(bytes).value_or(Json());

    return { status, {}, std::uint64_t(std::max<std::int64_t>(0, answer["have"].asInt())), {} };
}

void PersonShelf::send(const std::string& method, const std::string& path, std::string body, bool wantsBytes, Done done)
{
    io::HttpRequest request;

    request.method = method;
    request.url = m_place.server + "/admin/files" + path;
    request.body = std::move(body);
    request.timeoutMs = kTimeoutMs;

    request.setHeader("Authorization", "Bearer " + m_place.token);
    request.setHeader("Content-Type", method == "POST" ? "application/json" : "application/octet-stream");

    const auto reply = std::make_shared<std::pair<int, std::string>>(0, std::string());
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

    handlers.onDone = [this, reply, wantsBytes, done = std::move(done)](const base::Error* e)
    {
        m_full = m_full || reply->first == kFull;

        if (reply->first >= 400)
        {
            m_said = fleet_client::ServerText::line(Json::parse(reply->second).value_or(Json())["message"].asString());
        }

        done(e ? Answer{} : read(reply->first, std::move(reply->second), wantsBytes));
    };

    m_http.send(std::move(request), std::move(handlers));
}

} // namespace updraft::file_post
