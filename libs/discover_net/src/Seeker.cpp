#include "updraft/discover_net/Seeker.h"

#include "Search.h"
#include "updraft/discover_net/Network.h"

#include <boost/asio.hpp>
#include <algorithm>
#include <string>

namespace updraft::discover
{

using Clock = std::chrono::steady_clock;

namespace
{

constexpr std::size_t kMostAnswers = 64; // somebody who sends thousands doesn't fill the memory

}

std::vector<Answer> Seeker::ask(const Question& question, const Enough& enough, const Stop& stop) const
{
    using namespace std::chrono_literals;

    const auto start = Clock::now();
    Search search(question.text(), m_options);
    std::vector<Answer> answers;

    auto again = { 0ms, 300ms, 1000ms }; // a datagram may get lost
    auto next = again.begin();
    while (Clock::now() - start < m_options.wait && !(stop && stop()) && answers.size() < kMostAnswers)
    {
        if (next != again.end() && Clock::now() - start >= *next)
        {
            search.send(m_options.port);
            ++next;
        }

        const std::string text = search.next(50ms);
        auto answer = text.empty() ? std::nullopt : Answer::parse(text);

        const auto isSame = [&answer](const Answer& other)
        {
            return other.key() == answer->key() && other.place() == answer->place();
        };

        if (!answer || !answer->isTo(question) || std::ranges::any_of(answers, isSame))
        {
            continue;
        }

        answers.push_back(*answer);

        if (enough && enough(*answer))
        {
            break;
        }
    }

    return answers;
}

} // namespace updraft::discover
