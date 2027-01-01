#include "updraft/legacy/ServerSearch.h"

#include "updraft/base/Crypto.h"
#include "updraft/legacy/Datagrams.h"

#include <utility>

namespace updraft::legacy
{

using discover::Answer;
using discover::Question;

std::string ServerSearch::fresh(const std::string& secret) const
{
    const auto now = m_host.now().time_since_epoch().count();

    return base::Crypto::hmacSha256("updraft where is the server " + std::to_string(now) + " " +
                                        std::to_string(m_host.uptimeSeconds()),
                                    secret)
        .substr(0, Question::kRandom);
}

std::optional<Answer> ServerSearch::server(const Trust& trust, const std::string& machine, const std::string& secret)
{
    const auto isOurs = [&](const Answer& answer)
    {
        return answer.problem(trust, machine, m_host.now()).empty();
    };

    auto answers = ask(Question::fleet(fresh(secret), trust.home()), isOurs);

    return answers.empty() ? std::nullopt : std::optional(std::move(answers.front()));
}

std::vector<Answer> ServerSearch::whoMade(const std::string& codeHash, const std::string& secret)
{
    const auto knows = [&codeHash](const Answer& answer)
    {
        return answer.knows(codeHash);
    };

    return ask(Question::code(fresh(secret), codeHash), knows);
}

// Each answer costs the checking of a signature, which takes seconds on the slowest of these computers.
std::vector<Answer> ServerSearch::ask(const Question& question, const Fits& fits)
{
    const auto line = m_host.datagrams();
    const std::string text = question.text();

    if (!line)
    {
        return {};
    }

    m_host.working("Looking for the fleet server");

    std::size_t heard = 0;
    for (int round = 0; round < 3; ++round) // a datagram may get lost
    {
        if (!line->shout(text, Question::kPort))
        {
            return {};
        }

        for (std::string got; heard < kMost && !(got = line->next(kPatience / 3)).empty(); ++heard)
        {
            auto answer = Answer::parse(got);
            if (answer && answer->isTo(question) && !answer->place().old.empty() && fits(*answer))
            {
                return { std::move(*answer) };
            }
        }

        if (!m_host.goesOn())
        {
            return {};
        }
    }

    return {};
}

} // namespace updraft::legacy
