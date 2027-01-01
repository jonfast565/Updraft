#include "FindDoor.h"

#include "updraft/base/Text.h"
#include "updraft/base/Url.h"
#include "updraft/model/KeyFingerprint.h"
#include "updraft/tls_openssl/OpenSsl.h"

using updraft::KeyFingerprint;
using updraft::base::Text;
using updraft::base::Time;
using updraft::base::Url;
using updraft::discover::Answer;
using updraft::discover::Place;
using updraft::discover::Question;

std::string FindDoor::problem(const Options& o)
{
    if (o.url.empty())
    {
        return {};
    }

    const auto url = Url::parse(o.url);

    return url && url->isPlainServer() && url->scheme() == "https"
               ? std::string()
               : "find-url is this server's https address as others reach it, such as https://fleet.example.com";
}

bool FindDoor::isLoopback(const std::string& bind)
{
    return bind.starts_with("127.") || bind == "::1" || bind == "localhost";
}

std::string FindDoor::reach(const std::string& bind, const Asker& asker)
{
    if (isLoopback(bind))
    {
        return asker.self ? "127.0.0.1" : std::string();
    }

    if (bind.empty() || bind == "0.0.0.0" || bind == "::")
    {
        return asker.here;
    }

    return Text::contains(bind, ":") ? "[" + bind + "]" : bind;
}

std::string FindDoor::start(const Options& o, const Doors& doors)
{
    if (!o.on)
    {
        return {};
    }

    if (!m_approver.on())
    {
        return "it has no account of its own to prove itself with (approve-as)";
    }

    m_opt = o;
    m_doors = doors;

    const auto plain = o.url.empty() ? std::nullopt : Url::parse(o.url);

    m_opt.url = plain ? plain->toString() : std::string();

    while (m_opt.url.ends_with('/'))
    {
        m_opt.url.pop_back();
    }

    m_tls = doors.certificate.empty() ? std::string() : updraft::tls::OpenSsl::keyHash(doors.certificate);

    const bool onlySelf = isLoopback(doors.bind) && (doors.oldPort <= 0 || isLoopback(doors.oldBind)) && o.url.empty();

    const auto onQuestion = [this](const Question& question, const Asker& asker)
    {
        return answer(question, asker);
    };

    std::string why;

    m_door.start(std::uint16_t(o.port), onlySelf, onQuestion, &why);
    return why;
}

std::optional<Place> FindDoor::placeFor(const Asker& asker) const
{
    Place place;

    const bool secure = !m_doors.certificate.empty();
    const std::string host = reach(m_doors.bind, asker);
    if (!m_opt.url.empty())
    {
        place.url = m_opt.url; // whoever stands there has a certificate of their own
    }
    else if (!host.empty() && (secure ? !m_tls.empty() : asker.self))
    {
        place.url = (secure ? "https://" : "http://") + host + ":" + std::to_string(m_doors.port);
        place.tls = m_tls;
    }

    const std::string old = m_doors.oldPort > 0 ? reach(m_doors.oldBind, asker) : std::string();
    if (!old.empty())
    {
        place.old = "http://" + old + ":" + std::to_string(m_doors.oldPort);
    }

    return place.url.empty() && place.old.empty() ? std::nullopt : std::optional(std::move(place));
}

// A machine asks for the root it was set up with, which may be older than today's.
std::optional<FindDoor::Meant> FindDoor::meant(const Question& question, updraft::base::TimePoint now) const
{
    const auto roots = m_trust.roots();

    if (roots.empty())
    {
        return std::nullopt;
    }

    if (question.what() == Question::For::Any)
    {
        return Meant
        {
            roots.back(),
            {}
        };
    }

    if (question.what() == Question::For::Code)
    {
        for (const std::string& code : m_machines.openCodes(now))
        {
            if (question.meansCode(code))
            {
                return Meant
                {
                    roots.back(),
                    code
                };
            }
        }

        return std::nullopt;
    }

    for (const auto& root : roots)
    {
        if (question.meansFleet(root.key()))
        {
            return Meant
            {
                root,
                {}
            };
        }
    }

    return std::nullopt;
}

std::string FindDoor::answer(const Question& question, const Asker& asker)
{
    const auto place = placeFor(asker);

    if (!place)
    {
        return {};
    }

    const auto now = Time::now();
    const std::lock_guard lock(m_lock);
    const auto who = meant(question, now);

    if (!who)
    {
        return {};
    }

    const std::string name = Text::leftUtf16(who->root.name(), Answer::kMaxName / 4); // four bytes a letter at most

    return m_approver.sayWhere(question, { KeyFingerprint::of(who->root.key()), name, *place }, who->code, now);
}
