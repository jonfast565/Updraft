#include "PapersCall.h"

#include "updraft/base/Crypto.h"
#include "updraft/base/Json.h"
#include "updraft/discover/Question.h"
#include "updraft/io/EventLoop.h"
#include "updraft/io_curl/CurlHttpClient.h"

#include <utility>

namespace updraft::fleet_find
{

using base::Json;
using discover::FleetPapers;
using discover::Question;

std::optional<FleetPapers> PapersCall::ask(const discover::Place& place, const std::string& home)
{
    const Question question = Question::fleet(base::Crypto::randomBytes(Question::kRandom), home);
    io::EventLoop loop;
    io::CurlHttpClient http(loop);
    std::string body;
    bool good = false;

    io::HttpRequest request;
    request.method = "POST";
    request.url = place.url + FleetPapers::kPath;
    request.body = Json().set("question", question.text()).dump();
    request.timeoutMs = kTimeoutMs;

    request.setHeader("Content-Type", "application/json");

    io::HttpClient::Handlers handlers;

    handlers.onData = [&body](std::string_view chunk)
    {
        body.append(chunk);
        return body.size() <= FleetPapers::kMaxBytes;
    };

    handlers.onDone = [&good, &loop](const base::Error* error)
    {
        good = !error;
        loop.stop();
    };

    http.send(std::move(request), std::move(handlers));
    loop.run();

    const auto json = good ? Json::parse(body) : std::nullopt;

    return json ? FleetPapers::read(*json) : std::nullopt;
}

} // namespace updraft::fleet_find
