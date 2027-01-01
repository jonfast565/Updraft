#include "ServerFinder.h"

#include "updraft/agent/TrustKeeper.h"
#include "updraft/base/Crypto.h"
#include "updraft/base/Fs.h"
#include "updraft/base/Time.h"
#include "updraft/io/Detours.h"

#include <algorithm>
#include <utility>

namespace updraft::agent
{

using base::Fs;
using discover::Answer;
using discover::FoundPlace;
using discover::Place;
using discover::Question;

ServerFinder::ServerFinder(Around around)
    : m_around(std::move(around)),
      m_origin(FoundPlace::originOf(m_around.config.report.url)),
      m_scheduler(m_around.scheduler),
      m_timer(m_scheduler)
{
    const auto callback = [this]
    {
        look();
    };

    m_timer.setCallback(callback);
}

ServerFinder::~ServerFinder()
{
    m_thread.stop();

    if (!m_now.empty())
    {
        io::Detours::clear(m_origin);
    }
}

std::optional<Place> ServerFinder::placeOf(const FoundPlace& place) const
{
    auto found = place.place(m_origin, m_around.trust.trust(), m_around.trust.machineHash(), base::Time::now());

    return found && !found->url.empty() ? found : std::nullopt;
}

void ServerFinder::load()
{
    if (on())
    {
        const auto moved = [this]
        {
            networkChanged();
        };

        m_watch = std::make_unique<NetworkWatch>(m_scheduler, moved);
    }

    const std::string file = m_around.config.stateDir + kFile;
    const auto text =
        !m_origin.empty() && Fs::existsAny(file) ? Fs::readFile(file, FoundPlace::kMaxBytes) : std::nullopt;

    if (!text)
    {
        return;
    }

    m_kept = FoundPlace::parse(*text);

    if (const auto& files = m_kept.files(); !m_around.trust.trust().file() && !files.trust.empty())
    {
        m_around.trust.take(files.trust, files.signature, files.roots); // which checks it
    }

    const auto there = placeOf(m_kept);

    // That switch is about looking: a server that was joined where it says it is keeps its own certificate.
    if (on() || (there && FoundPlace::originOf(there->url) == m_origin))
    {
        go(m_kept);
    }
}

void ServerFinder::go(const FoundPlace& place)
{
    const auto there = placeOf(place);

    m_now = {};

    if (there && io::Detours::set(m_origin, { there->url, there->tls }))
    {
        m_now = place;
    }
    else
    {
        io::Detours::clear(m_origin);
    }
}

void ServerFinder::trustChanged()
{
    if (!m_now.empty() && !placeOf(m_now))
    {
        m_around.voice.record("warn", {}, "the fleet server that was found is none of the fleet's any more");
        go({});
    }
}

void ServerFinder::heard(bool there)
{
    if (!on())
    {
        return;
    }

    if (!there)
    {
        m_silent = true;

        if (!m_looking && !m_timer.isActive())
        {
            // right after the start it was silent for nobody knows how long
            lookIn(m_heard ? silence() : std::chrono::milliseconds(0));
        }

        return;
    }

    m_heard = true;
    m_silent = false;
    m_timer.stop();

    if (m_now.empty() || m_now.dump() == m_kept.dump())
    {
        return;
    }

    m_kept = m_now;
    m_around.voice.record("info", {}, "the fleet server is now at " + placeOf(m_now).value_or(Place()).url);

    std::string why;
    if (!Fs::writeFileAtomic(m_around.config.stateDir + kFile, m_kept.dump(), Fs::Access::Private, &why))
    {
        m_around.voice.log("warn", {}, "where the fleet server was found could not be saved: " + why);
    }
}

void ServerFinder::networkChanged()
{
    if (on() && m_silent && !m_looking)
    {
        m_around.tryNow();
        lookIn(std::chrono::seconds(5)); // unless that helped
    }
}

std::chrono::milliseconds ServerFinder::silence()
{
    return std::chrono::milliseconds(std::int64_t(double(std::chrono::milliseconds(kSilence).count()) *
                                                  std::uniform_real_distribution<double>(1, 1.2)(m_random)));
}

void ServerFinder::lookIn(std::chrono::milliseconds delay)
{
    m_timer.start(delay);
}

void ServerFinder::look()
{
    const Trust& trust = m_around.trust.trust();

    if (trust.home().empty() || m_looking)
    {
        return;
    }

    m_looking = true;

    const auto work = [this, trust, machine = m_around.trust.machineHash()]
    {
        const Question question = Question::fleet(base::Crypto::randomBytes(Question::kRandom), trust.home());

        const auto isOurs = [&trust, &machine](const Answer& answer)
        {
            return !answer.place().url.empty() && answer.problem(trust, machine, base::Time::now()).empty();
        };

        const auto stop = [this]
        {
            return m_thread.stopping().load();
        };

        auto answers = m_around.seek(question, isOurs, stop);

        const auto isNot = [&isOurs](const Answer& answer)
        {
            return !isOurs(answer);
        };

        answers.erase(std::remove_if(answers.begin(), answers.end(), isNot), answers.end());

        const auto tell = [this, answers]
        {
            found(answers);
        };

        m_scheduler.post(tell);
    };

    m_thread.start(work);
}

// Without an answer it takes turns: the address in the settings, and the one that worked last.
void ServerFinder::found(const std::vector<Answer>& answers)
{
    m_looking = false;

    if (!m_silent)
    {
        return; // it came back by itself meanwhile
    }

    const bool wasThere = !m_now.empty();

    go(!answers.empty() ? FoundPlace(m_origin, answers.front().text()) : wasThere ? FoundPlace() : m_kept);
    lookIn(silence());

    if (!answers.empty() || wasThere != !m_now.empty())
    {
        m_around.tryNow();
    }
}

} // namespace updraft::agent
