#include "updraft/fleet_find/FleetFinder.h"

#include "PapersCall.h"
#include "updraft/base/AppPaths.h"
#include "updraft/base/Crypto.h"
#include "updraft/base/Fs.h"
#include "updraft/base/Json.h"
#include "updraft/base/Time.h"
#include "updraft/io/Detours.h"
#include "updraft/model/KeyFingerprint.h"

#include <algorithm>
#include <utility>

namespace updraft::fleet_find
{

using base::Fs;
using base::Json;
using base::Time;
using discover::Answer;
using discover::FoundPlace;
using discover::Question;
using discover::Seeker;

namespace
{

constexpr std::size_t kMost = 50; // servers that are kept
constexpr std::size_t kMaxFile = 8 * 1024 * 1024;

}

std::string FleetFinder::fresh()
{
    return base::Crypto::randomBytes(Question::kRandom);
}

FleetFinder::FleetFinder(std::string file, keys::KnownFleet& known, Seeker::Ask ask)
    : m_file(std::move(file)),
      m_known(known),
      m_ask(std::move(ask))
{}

std::string FleetFinder::systemFile()
{
    return base::AppPaths::stateDir(base::AppPaths::Scope::User) + "/found-servers.json";
}

void FleetFinder::restore()
{
    const auto text = m_file.empty() || !Fs::existsAny(m_file) ? std::nullopt : Fs::readFile(m_file, kMaxFile);
    const Json all = text ? Json::parse(*text).value_or(Json()) : Json();

    if (!all.isObject())
    {
        return;
    }

    const std::lock_guard lock(m_lock);

    for (const auto& [origin, place] : all.object())
    {
        FoundPlace found = FoundPlace::parse(place.asString());
        if (m_kept.size() < kMost && FoundPlace::originOf(origin) == origin && go(origin, found))
        {
            m_kept[origin] = std::move(found);
        }
    }
}

// With the lock held.
bool FleetFinder::go(const std::string& origin, const FoundPlace& place)
{
    const auto there = place.place(origin, m_known.trust(), {}, Time::now());
    if (!there || there->url.empty() || !io::Detours::set(origin, { there->url, there->tls }))
    {
        return false;
    }

    m_now[origin] = place;
    return true;
}

bool FleetFinder::proves(const Answer& answer)
{
    if (answer.place().url.empty())
    {
        return false;
    }

    if (answer.problem(m_known.trust(), {}, Time::now()).empty())
    {
        return true;
    }

    const std::string home = m_known.trust().home();

    if (home.empty() || answer.about().fleet != KeyFingerprint::of(home))
    {
        return false;
    }

    // A program that knows the root and has no trust file yet, or one from before this server was in it. Its line
    // needs no proof for this: what comes back is approved by the root, or it is not taken.
    const std::string origin = FoundPlace::originOf(answer.place().url);
    const auto before = io::Detours::forUrl(answer.place().url);

    io::Detours::set(origin, { answer.place().url, answer.place().tls });

    const auto papers = PapersCall::ask(answer.place(), home);
    std::string why;

    if (before)
    {
        io::Detours::set(origin, *before);
    }
    else
    {
        io::Detours::clear(origin);
    }

    if (papers)
    {
        m_known.take(papers->trust, papers->signature, &why, papers->chain);
    }

    return papers && answer.problem(m_known.trust(), {}, Time::now()).empty();
}

std::optional<Answer> FleetFinder::ours(const Seeker::Stop& stop)
{
    const std::string home = m_known.trust().home();

    if (home.empty())
    {
        return std::nullopt;
    }

    const auto isOurs = [this](const Answer& answer)
    {
        return !answer.place().url.empty() && answer.problem(m_known.trust(), {}, Time::now()).empty();
    };

    for (Answer& answer : m_ask(Question::fleet(fresh(), home), isOurs, stop))
    {
        if (proves(answer))
        {
            return std::move(answer);
        }
    }

    return std::nullopt;
}

std::vector<FleetFinder::Found> FleetFinder::look(const Seeker::Stop& stop)
{
    std::vector<Found> all;

    const auto add = [&all](const Answer& answer, bool proven)
    {
        const std::string& url = answer.place().url;

        const auto isIt = [&url](const Found& one)
        {
            return one.url == url;
        };

        if (!url.empty() && std::ranges::none_of(all, isIt))
        {
            all.push_back({ answer.about().name, url, answer.about().fleet, proven });
        }
    };

    if (const auto mine = ours(stop))
    {
        add(*mine, true);

        // Its certificate may be one that only the fleet vouches for.
        const FoundPlace here(mine->place().url, mine->text());
        const std::lock_guard lock(m_lock);

        go(FoundPlace::originOf(mine->place().url), here);
    }

    if (stop && stop())
    {
        return all;
    }

    for (const Answer& answer : m_ask(Question::any(fresh()), {}, stop))
    {
        add(answer, answer.problem(m_known.trust(), {}, Time::now()).empty());
    }

    return all;
}

bool FleetFinder::seek(const std::string& server, const Seeker::Stop& stop)
{
    const std::string origin = FoundPlace::originOf(server);
    const auto found = origin.empty() ? std::nullopt : ours(stop);

    if (!found)
    {
        return false;
    }

    const std::lock_guard lock(m_lock);

    return go(origin, FoundPlace(origin, found->text()));
}

void FleetFinder::worked(const std::string& server)
{
    const std::lock_guard lock(m_lock);
    const std::string origin = FoundPlace::originOf(server);
    const auto now = m_now.find(origin);

    if (now == m_now.end())
    {
        return;
    }

    const auto kept = m_kept.find(origin);

    if (kept != m_kept.end() && kept->second.dump() == now->second.dump())
    {
        return;
    }

    if (kept != m_kept.end() || m_kept.size() < kMost)
    {
        m_kept[origin] = now->second;
        save();
    }
}

std::string FleetFinder::placeOf(const std::string& server) const
{
    const std::lock_guard lock(m_lock);
    const std::string origin = FoundPlace::originOf(server);
    const auto it = m_now.find(origin);
    const auto there = it == m_now.end() ? std::nullopt : it->second.place(origin, m_known.trust(), {}, Time::now());

    return there && FoundPlace::originOf(there->url) != origin ? there->url : std::string();
}

// What can't be kept is found again the next time.
void FleetFinder::save() const
{
    if (m_file.empty())
    {
        return;
    }

    Json all = Json::Object{};

    for (const auto& [origin, place] : m_kept)
    {
        all.set(origin, place.dump());
    }

    Fs::makeDirs(Fs::utf8(Fs::path(m_file).parent_path()));
    Fs::writeFileAtomic(m_file, all.dump(), Fs::Access::Private);
}

} // namespace updraft::fleet_find
