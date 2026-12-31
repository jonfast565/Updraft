#include "ReleaseFollower.h"

#include "updraft/accounts/SsoConfig.h"
#include "updraft/base/Fs.h"
#include "updraft/base/Text.h"
#include "updraft/base/Url.h"
#include "updraft/github/ReleaseDocuments.h"
#include "updraft/github/RepoRef.h"
#include "updraft/io/Timer.h"
#include "updraft/model/Catalog.h"
#include "updraft/model/Manifest.h"

#include <algorithm>
#include <ranges>

using namespace updraft;
using base::Text;
using base::Time;
using State = FollowedReleases::State;
using Entry = FollowedReleases::Entry;

ReleaseFollower::~ReleaseFollower()
{
    {
        const std::lock_guard lock(m_wakeLock);

        m_stop = true;
    }

    m_wake.notify_all();

    if (m_thread.joinable())
    {
        m_thread.join();
    }
}

std::string ReleaseFollower::problem(const Options& o)
{
    return accounts::SsoConfig::safeUrl(o.api, true)
               ? std::string()
               : "github-api must be an https address, such as https://github.example.com/api/v3";
}

void ReleaseFollower::start()
{
    const auto work = [this]
    {
        run();
    };

    m_thread = std::thread(work);
}

void ReleaseFollower::look()
{
    {
        const std::lock_guard lock(m_wakeLock);

        m_poked = true;
    }

    m_wake.notify_all();
}

bool ReleaseFollower::stopping() const
{
    const std::lock_guard lock(m_wakeLock);

    return m_stop;
}

bool ReleaseFollower::asked() const
{
    const std::lock_guard lock(m_wakeLock);

    return m_all;
}

std::optional<ReleaseFollower::Answer> ReleaseFollower::handle(const std::string& method, const std::string& path,
                                                               const Json& body, const std::string& by, TimePoint now)
{
    const auto lookAtAll = [this]
    {
        {
            const std::lock_guard lock(m_wakeLock);

            m_all = true;
        }

        look();
    };

    if (path == "/admin/releases/check" && method == "POST")
    {
        for (const Want& want : wanted(now))
        {
            m_looks[want.key()].busy = true; // from the click on
        }

        lookAtAll();

        return Answer
        {
            200,
            Json().set("ok", true)
        };
    }

    if (path != "/admin/releases/source")
    {
        return std::nullopt;
    }

    if (method == "PUT")
    {
        const std::string token = body["token"].asString();

        const auto isPlain = [](char c)
        {
            return c > ' ' && c < 0x7f;
        };

        if (!body["token"].isString() || token.size() > kMaxToken || !std::ranges::all_of(token, isPlain))
        {
            return Answer
            {
                400,
                Json().set("message", "The token must be one word, or empty.").set("ok", false)
            };
        }

        if (!m_around.kept.setToken(token, by, now))
        {
            return Answer
            {
                500,
                Json().set("message", "The server could not keep it.").set("ok", false)
            };
        }

        for (auto& [key, look] : m_looks)
        {
            look.notBefore.reset(); // a limit is of the token
        }

        m_around.audit.changed("release-token", token.empty() ? "removed" : "set", Json(), now);
        lookAtAll();
    }

    return Answer
    {
        200,
        Json().set("token_set", !m_around.kept.token().empty()).set("api", m_opt.api).set("ok", true)
    };
}

std::vector<ReleaseFollower::Want> ReleaseFollower::wanted(TimePoint now) const
{
    const auto text = base::Fs::readFile(m_around.folder + "/" + Catalog::kName, Catalog::kMaxBytes);
    const auto catalog = text ? Catalog::parse(*text, nullptr) : std::nullopt;
    std::vector<Want> out;

    if (!catalog)
    {
        return out;
    }

    const Trust& trust = m_around.trust.now();
    for (const Catalog::Package& package : catalog->packages)
    {
        const auto grant = Catalog::grantOf(package, trust, {}, now, nullptr);
        if (grant && grant->kind == Grant::Kind::Release && !grant->repo.empty())
        {
            out.push_back({ package.id, grant->repo });
        }
    }

    return out;
}

bool ReleaseFollower::stillWanted(const Want& w, TimePoint now) const
{
    const auto isIt = [&w](const Want& one)
    {
        return one.key() == w.key();
    };

    return std::ranges::any_of(wanted(now), isIt);
}

ReleaseFollower::Json ReleaseFollower::state(TimePoint now) const
{
    Json all = Json::Array{};

    for (const Want& want : wanted(now))
    {
        const auto found = m_looks.find(want.key());
        const Look look = found == m_looks.end() ? Look() : found->second;
        const auto kept = m_around.kept.of(want.package, want.repo);
        Json one = Json()
                       .set("package", want.package)
                       .set("repository", want.repo)
                       .set("busy", look.busy)
                       .set("problem", look.problem);

        if (look.at)
        {
            one.set("looked", Time::toIso(*look.at));
        }

        if (!look.coming.empty())
        {
            one.set("coming", Json().set("version", look.coming).set("have", look.have).set("size", look.size));
        }

        if (!kept.empty())
        {
            const Entry& newest = kept.back();

            one.set("newest", Json()
                                  .set("tag", newest.tag)
                                  .set("version", newest.version)
                                  .set("published", newest.published)
                                  .set("state", FollowedReleases::name(newest.state))
                                  .set("why", newest.why));
        }

        all.push(std::move(one));
    }

    return all;
}

std::vector<ReleaseFollower::Want> ReleaseFollower::due(TimePoint now, bool all) const
{
    std::vector<Want> out = wanted(now);

    const auto canWait = [&](const Want& want)
    {
        const auto found = m_looks.find(want.key());

        if (found == m_looks.end())
        {
            return false;
        }

        const Look& look = found->second;
        const bool paused = look.notBefore && now < *look.notBefore;

        return paused || (!all && look.at && now - *look.at < m_opt.every);
    };

    std::erase_if(out, canWait);
    return out;
}

void ReleaseFollower::run()
{
    m_loop = std::make_unique<io::EventLoop>();
    m_http = std::make_unique<io::CurlHttpClient>(*m_loop);

    if (m_opt.api.starts_with("http://")) // this very computer
    {
        const auto resolver = [](const std::string&)
        {
            return io::ProxyChoice::direct();
        };

        m_http->setProxyResolver(resolver);
    }

    while (!stopping())
    {
        bool all = false;

        {
            const std::lock_guard lock(m_wakeLock);

            m_poked = false;
            std::swap(all, m_all);
        }

        round(all);
        waitForNext();
    }

    m_github.reset();
    m_http.reset();
    m_loop.reset();
}

void ReleaseFollower::waitForNext()
{
    std::unique_lock lock(m_wakeLock);

    const auto isWoken = [this]
    {
        return m_stop || m_poked;
    };

    m_wake.wait_for(lock, std::min<std::chrono::milliseconds>(m_opt.every, std::chrono::minutes(1)), isWoken);
}

void ReleaseFollower::round(bool all)
{
    std::vector<Want> wants;

    {
        const std::lock_guard lock(m_around.lock);

        wants = due(Time::now(), all);
        connect();

        for (auto& [key, look] : m_looks)
        {
            look.busy = false;
        }

        for (const Want& want : wants)
        {
            m_looks[want.key()].busy = true;
        }

        const auto followed = wanted(Time::now());

        const auto isGone = [&followed](const auto& look)
        {
            const auto isIt = [&look](const Want& want)
            {
                return want.key() == look.first;
            };

            return std::ranges::none_of(followed, isIt);
        };

        std::erase_if(m_looks, isGone);
    }

    for (const Want& want : wants)
    {
        if (stopping())
        {
            return;
        }

        follow(want, all);

        const std::lock_guard lock(m_around.lock);
        Look& look = m_looks[want.key()];

        look.at = Time::now();
        look.busy = asked(); // then the next round comes at once

        look.coming.clear();
        m_around.changed();
    }
}

void ReleaseFollower::connect()
{
    std::string token = m_around.kept.token();

    if (m_github && token == m_token)
    {
        return;
    }

    m_token = std::move(token);

    GitHubConfig config;
    config.apiBase = m_opt.api;
    config.token = m_token;
    config.userAgent = "updraftfleetd";

    m_github = std::make_unique<GitHubClient>(std::move(config), *m_http);
}

template <typename T>
base::Result<T> ReleaseFollower::answerOf(const std::function<void(std::function<void(base::Result<T>)>)>& ask)
{
    auto answer = std::make_shared<std::optional<base::Result<T>>>();
    io::Timer watch(*m_loop); // whether the server ends

    const auto check = [&]
    {
        if (stopping())
        {
            m_loop->stop();
        }
        else
        {
            watch.start(std::chrono::milliseconds(100));
        }
    };

    watch.setCallback(check);
    check();

    const auto onAnswer = [answer, loop = m_loop.get()](base::Result<T> r)
    {
        *answer = std::move(r);

        loop->stop();
    };

    ask(onAnswer);
    m_loop->run();
    return *answer ? std::move(**answer) : base::Result<T>(base::Error
    {
        base::Error::Kind::Cancelled,
        "stopped"
    });
}

void ReleaseFollower::pause(std::chrono::milliseconds time)
{
    std::unique_lock lock(m_wakeLock);

    const auto isOver = [this]
    {
        return m_stop;
    };

    m_wake.wait_for(lock, time, isOver);
}

std::string ReleaseFollower::said(const base::Error& e)
{
    if (e.httpStatus == 401)
    {
        return "GitHub refused the token.";
    }

    if (e.kind == base::Error::Kind::NotFound)
    {
        return "There is no such repository, or it needs a token that may read it.";
    }

    if (e.kind == base::Error::Kind::RateLimited)
    {
        return "GitHub allows no more requests for now. A token allows more.";
    }

    return "GitHub could not be read: " + e.message;
}

ReleaseFollower::Outcome ReleaseFollower::trouble(const Want& w, const std::string& what)
{
    const std::lock_guard lock(m_around.lock);

    m_looks[w.key()].problem = what;
    return Outcome::Stop;
}

ReleaseFollower::Outcome ReleaseFollower::trouble(const Want& w, const base::Error& e)
{
    trouble(w, said(e));

    if (e.kind == base::Error::Kind::RateLimited && e.retryAfter)
    {
        const std::lock_guard lock(m_around.lock);

        // the limit is of the token or of this address: it holds for all of them
        for (const Want& one : wanted(Time::now()))
        {
            m_looks[one.key()].notBefore = std::min(*e.retryAfter, Time::now() + std::chrono::hours(2));
        }
    }

    return Outcome::Stop;
}

ReleaseFollower::Outcome ReleaseFollower::settle(Entry* entry, State state, const std::string& why)
{
    entry->state = state;
    entry->why = why;

    const std::lock_guard lock(m_around.lock);

    m_around.kept.keep(*entry, Time::now());
    m_around.changed();
    return state == State::Taken ? Outcome::Taken : Outcome::GoOn;
}

// Nothing was taken yet: all of them, the newest first. Else those since the first one that was, the oldest first.
std::vector<Release> ReleaseFollower::worthALook(const std::vector<Entry>& kept, std::vector<Release> all,
                                                 bool* first) const
{
    const auto ageOf = [](const Release& r)
    {
        return std::pair(Time::toIso(*r.publishedAt), r.id);
    };

    const auto isNone = [](const Release& r)
    {
        return r.draft || !r.publishedAt || r.tag.empty();
    };

    std::erase_if(all, isNone);

    const auto isSettled = [](const Entry& e)
    {
        return e.settled();
    };

    const auto start = std::ranges::find_if(kept, isSettled);

    *first = start == kept.end();
    if (*first)
    {
        std::ranges::sort(all, std::greater(), ageOf);
        return all;
    }

    const auto isOver = [&](const Release& r)
    {
        const auto isIt = [&](const Entry& e)
        {
            return e.tag == r.tag && e.settled();
        };

        return ageOf(r) <= start->age() || std::ranges::any_of(kept, isIt);
    };

    std::erase_if(all, isOver);
    std::ranges::sort(all, std::less(), ageOf);
    return all;
}

void ReleaseFollower::follow(const Want& w, bool all)
{
    const auto ask = [&](std::function<void(base::Result<std::vector<Release>>)> done)
    {
        m_github->releases(RepoRef::parse(w.repo), std::move(done));
    };

    const auto found = answerOf<std::vector<Release>>(ask);

    if (!found)
    {
        trouble(w, found.error());
        return;
    }

    std::vector<Entry> kept;

    {
        const std::lock_guard lock(m_around.lock);

        m_looks[w.key()].problem.clear();
        kept = m_around.kept.of(w.package, w.repo);
    }

    bool first = false;
    for (const Release& release : worthALook(kept, *found, &first))
    {
        const Outcome outcome = consider(w, release, all);
        if (outcome == Outcome::Stop || stopping() || (first && outcome == Outcome::Taken))
        {
            return;
        }
    }
}

ReleaseFollower::Outcome ReleaseFollower::consider(const Want& w, const Release& release, bool again)
{
    const ReleaseDocuments documents = ReleaseDocuments::of(release, w.package);

    if (!documents.there() && !ReleaseDocuments::all(release).empty())
    {
        return Outcome::GoOn; // of another product in the same repository
    }

    Entry entry;
    entry.package = w.package;
    entry.repo = w.repo;
    entry.tag = release.tag;
    entry.id = release.id;
    entry.published = Time::toIso(*release.publishedAt);

    if (!documents.there())
    {
        return settle(&entry, State::Waiting, "It has no approved manifest.");
    }

    {
        const std::lock_guard lock(m_around.lock);
        const auto& trust = m_around.trust.now().file();

        entry.seen = std::to_string(documents.manifest->id) + "." + std::to_string(documents.signature->id) + "." +
                     std::to_string(trust ? trust->serial : 0);

        const auto isJudged = [&](const Entry& e)
        {
            return e.tag == entry.tag && e.state == State::Refused && e.seen == entry.seen;
        };

        if (!again && std::ranges::any_of(m_around.kept.of(w.package, w.repo), isJudged))
        {
            return Outcome::GoOn;
        }
    }

    const auto textOf = [this](const ReleaseAsset& asset, std::int64_t most)
    {
        const auto ask = [&](std::function<void(base::Result<std::string>)> done)
        {
            m_github->fetchAsset(asset, std::move(done), most);
        };

        return answerOf<std::string>(ask);
    };

    const auto manifest = textOf(*documents.manifest, kMaxManifest);

    if (!manifest)
    {
        return trouble(w, manifest.error());
    }

    const auto signature = textOf(*documents.signature, kMaxSignature);

    if (!signature)
    {
        return trouble(w, signature.error());
    }

    std::string why;
    const auto read = Manifest::fromJson(*manifest, &why);

    if (!read)
    {
        return settle(&entry, State::Refused, "The manifest is not valid: " + why);
    }

    entry.version = read->version.toString();

    if (read->product != w.package)
    {
        return settle(&entry, State::Refused, "It is a release of " + read->product + ".");
    }

    // under the version, as whoever sends one puts it: the machines look for it there
    entry.folder = "v" + entry.version;
    return bring(w, release, &entry,
                 Json().set("manifest", *manifest).set("signature", *signature).set("tag", entry.folder));
}

ReleaseFollower::Outcome ReleaseFollower::bring(const Want& w, const Release& release, Entry* entry,
                                                const Json& documents)
{
    const auto begin = [&]() -> std::optional<Answer>
    {
        const std::lock_guard lock(m_around.lock);

        return stillWanted(w, Time::now()) // it may have been withdrawn meanwhile
                   ? std::optional(m_around.repository.begin(documents, Time::now(), w.repo))
                   : std::nullopt;
    };

    // twice: what the first says is missing, and whether all of it is there then
    for (const bool last : { false, true })
    {
        const auto answer = begin();

        if (!answer)
        {
            return Outcome::Stop;
        }

        if (answer->body["done"].asBool())
        {
            return settle(entry, State::Taken);
        }

        if (answer->status == 400 || answer->status == 409)
        {
            return settle(entry, State::Refused, answer->body["message"].asString());
        }

        if (answer->status != 200 || last)
        {
            return trouble(w, last ? "It did not arrive completely." : answer->body["message"].asString());
        }

        const Json files = answer->body["files"];

        {
            const std::lock_guard lock(m_around.lock);
            Look& look = m_looks[w.key()];

            look.coming = entry->version;
            look.have = look.size = 0;

            for (const Json& file : files.array())
            {
                look.have += file["have"].asInt();
                look.size += file["size"].asInt();
            }
        }

        const std::string id = answer->body["id"].asString();
        for (std::size_t i = 0; i < files.size(); ++i)
        {
            const ReleaseAsset* asset = release.asset(files[i]["name"].asString());

            if (!asset)
            {
                const std::lock_guard lock(m_around.lock);

                m_around.repository.drop(id);
            }

            const Outcome outcome =
                asset ? bringFile(w, *asset, id, i, files[i], entry)
                      : settle(entry, State::Waiting, files[i]["name"].asString() + " is not in the release yet.");
            if (outcome != Outcome::Taken)
            {
                return outcome;
            }
        }
    }

    return Outcome::Stop;
}

base::Result<std::string> ReleaseFollower::piece(const ReleaseAsset& asset, std::int64_t from, std::int64_t count)
{
    const auto ask = [&](std::function<void(base::Result<std::string>)> done)
    {
        m_github->fetchPart(asset, from, count, std::move(done));
    };

    for (int tries = 1;; ++tries)
    {
        auto got = answerOf<std::string>(ask);

        if (got && got->empty())
        {
            got = base::Error
            {
                base::Error::Kind::Network,
                asset.name + " ends too early"
            };
        }

        if (got || tries == kTries || stopping() || got.error().kind == base::Error::Kind::RateLimited)
        {
            return got;
        }

        pause(m_opt.pause * tries);
    }
}

ReleaseFollower::Outcome ReleaseFollower::bringFile(const Want& w, const ReleaseAsset& asset, const std::string& id,
                                                    std::size_t number, const Json& file, Entry* entry)
{
    const std::int64_t size = file["size"].asInt();
    std::int64_t have = file["have"].asInt();
    bool ready = file["ready"].asBool();
    bool again = false; // it arrived once, and was not what was approved
    while (!ready)
    {
        std::string bytes;

        if (have < size)
        {
            auto got = piece(asset, have, std::min(kPiece, size - have));

            if (!got)
            {
                return trouble(w, got.error());
            }

            bytes = std::move(*got);
        }

        const std::lock_guard lock(m_around.lock);
        const Answer answer =
            m_around.repository.take(id, std::to_string(number), std::to_string(have), bytes, Time::now());

        if (answer.status == 200)
        {
            m_looks[w.key()].have += answer.body["have"].asInt() - have;
            have = answer.body["have"].asInt();
            ready = answer.body["ready"].asBool();
            continue;
        }

        if (answer.status != 422)
        {
            m_looks[w.key()].problem = answer.body["message"].asString();
            return Outcome::Stop;
        }

        if (again)
        {
            entry->state = State::Refused;
            entry->why = asset.name + " is not what was approved.";
            m_around.repository.drop(id);
            m_around.kept.keep(*entry, Time::now());
            return Outcome::GoOn;
        }

        again = true;
        m_looks[w.key()].have -= have;
        have = 0;
    }

    return Outcome::Taken;
}
