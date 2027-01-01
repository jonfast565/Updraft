#include "updraft/agent/FleetByCode.h"

#include "updraft/base/Crypto.h"
#include "updraft/base/Json.h"
#include "updraft/base/Time.h"
#include "updraft/certs/Certificate.h"
#include "updraft/io/Detours.h"
#include "updraft/model/MachineKey.h"

#include <algorithm>
#include <utility>

namespace updraft::agent
{

using base::Json;
using certs::Certificate;
using discover::Answer;
using discover::FleetPapers;
using discover::Question;

namespace
{

constexpr int kTimeoutMs = 20000;

}

FleetByCode::FleetByCode(io::Scheduler& scheduler, std::unique_ptr<io::HttpClient> http, discover::Seeker::Ask seek)
    : m_http(std::move(http)),
      m_seek(std::move(seek)),
      m_scheduler(scheduler)
{}

FleetByCode::~FleetByCode()
{
    m_thread.stop();
}

void FleetByCode::end(const std::optional<Found>& found, const std::string& why)
{
    const Done done = std::exchange(m_done, {});

    m_answers.clear();
    done(found, why);
}

void FleetByCode::find(const std::string& code, const std::string& machineId, Done done)
{
    std::string why;

    m_done = std::move(done);
    m_machineId = machineId;
    m_why.clear();
    m_code = EnrollCode::parse(code, &why);

    if (!m_code)
    {
        return end({}, why);
    }

    const auto work = [this, hash = m_code->hash()]
    {
        const auto knows = [&hash](const Answer& answer)
        {
            return !answer.place().url.empty() && answer.knows(hash);
        };

        const auto stop = [this]
        {
            return m_thread.stopping().load();
        };

        auto answers = m_seek(Question::code(base::Crypto::randomBytes(Question::kRandom), hash), knows, stop);

        const auto isOther = [&knows](const Answer& answer)
        {
            return !knows(answer);
        };

        answers.erase(std::remove_if(answers.begin(), answers.end(), isOther), answers.end());

        const auto tell = [this, answers]
        {
            found(answers);
        };

        m_scheduler.post(tell);
    };

    m_thread.start(work);
}

void FleetByCode::found(std::vector<Answer> answers)
{
    m_answers = std::move(answers);
    std::ranges::reverse(m_answers); // the first is taken from the end
    m_why = "no fleet server on this network knows this code: give its address and the fleet's root certificate";
    askNext();
}

void FleetByCode::askNext()
{
    if (m_answers.empty())
    {
        return end({}, m_why);
    }

    const Answer answer = m_answers.back();
    const discover::Place& place = answer.place();

    m_answers.pop_back();
    io::Detours::set(place.url, { place.url, place.tls }); // it may have a certificate that only its fleet vouches for

    io::HttpRequest request;
    request.method = "POST";
    request.url = place.url + FleetPapers::kPath;
    request.body = Json().set("code", m_code->hash()).dump();
    request.timeoutMs = kTimeoutMs;

    request.setHeader("Content-Type", "application/json");

    const auto body = std::make_shared<std::string>();
    io::HttpClient::Handlers handlers;

    handlers.onData = [body](std::string_view chunk)
    {
        body->append(chunk);
        return body->size() <= FleetPapers::kMaxBytes;
    };

    handlers.onDone = [this, answer, body](const base::Error* error)
    {
        if (error)
        {
            m_why = "the fleet server at " + answer.place().url + " does not answer: " + error->message;
            return askNext();
        }

        took(answer, *body);
    };

    m_http->send(std::move(request), std::move(handlers));
}

void FleetByCode::took(const Answer& answer, const std::string& body)
{
    std::optional<Found> found;

    m_why = check(answer, body, &found);

    if (found)
    {
        return end(found, {});
    }

    askNext();
}

std::string FleetByCode::check(const Answer& answer, const std::string& body, std::optional<Found>* out) const
{
    const auto json = Json::parse(body);
    const auto papers = json ? FleetPapers::read(*json) : std::nullopt;

    if (!papers)
    {
        const std::string said = json ? (*json)["message"].asString() : std::string();

        return "the fleet server did not say which fleet it is" + (said.empty() ? std::string() : ": " + said);
    }

    std::string why;
    const auto proven = papers->prove(*m_code, answer, m_machineId, base::Time::now(), &why);
    const auto root = proven ? Certificate::parse(proven->root, &why) : std::nullopt;

    if (root)
    {
        // Here the accounts' certificates are checked, too, which the old clients can't.
        Trust trust = Certificate::trustIn(*root);
        const auto taken = trust.take(papers->trust, papers->signature, &why, papers->chain);
        const std::string machine = MachineKey::idFor(trust.home(), m_machineId);

        why = taken == Trust::Taken::Changed ? answer.problem(trust, machine, base::Time::now()) : why;
    }

    if (root && why.empty())
    {
        *out = Found
        {
            root->pem(),
            answer.place().url,
            { answer.place().url, answer.text(), { papers->trust, papers->signature, papers->chain } }
        };
    }

    return why;
}

} // namespace updraft::agent
