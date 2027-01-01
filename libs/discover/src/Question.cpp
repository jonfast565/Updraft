#include "updraft/discover/Question.h"

#include "updraft/base/Crypto.h"
#include "updraft/base/Json.h"

#include <utility>

namespace updraft::discover
{

using base::Crypto;
using base::Json;

namespace
{

constexpr std::size_t kTag = 32;

}

Question::Question(For what, std::string random, std::string tag)
    : m_for(what),
      m_random(std::move(random)),
      m_tag(std::move(tag))
{}

std::string Question::name(For what)
{
    return what == For::Fleet ? "fleet" : what == For::Code ? "code" : "any";
}

std::string Question::tagFor(For what, std::string_view random, std::string_view secret)
{
    return Crypto::hmacSha256("updraft-find-" + name(what) + "-v1\n" + std::string(random), secret);
}

Question Question::fleet(std::string random, std::string_view home)
{
    std::string tag = tagFor(For::Fleet, random, home);

    return { For::Fleet, std::move(random), std::move(tag) };
}

Question Question::code(std::string random, std::string_view hash)
{
    std::string tag = tagFor(For::Code, random, hash);

    return { For::Code, std::move(random), std::move(tag) };
}

Question Question::any(std::string random)
{
    return { For::Any, std::move(random), {} };
}

std::string Question::text() const
{
    Json json = Json()
                    .set("updraft", "find")
                    .set("format", 1)
                    .set("for", name(m_for))
                    .set("random", Crypto::toBase64(m_random));

    if (m_for != For::Any)
    {
        json.set("tag", Crypto::toBase64(m_tag));
    }

    json.set("pad", "");

    const std::size_t bare = json.dump().size();

    return json.set("pad", std::string(kBytes - bare, '.')).dump();
}

std::optional<Question> Question::parse(std::string_view datagram)
{
    if (datagram.size() != kBytes)
    {
        return std::nullopt;
    }

    const auto json = Json::parse(datagram);

    if (!json || !json->isObject() || (*json)["updraft"].asString() != "find" || (*json)["format"].integer() != 1)
    {
        return std::nullopt;
    }

    auto random = Crypto::fromBase64((*json)["random"].asString(), kRandom);

    if (!random)
    {
        return std::nullopt;
    }

    for (const For what : { For::Fleet, For::Code })
    {
        if ((*json)["for"].asString() == name(what))
        {
            auto tag = Crypto::fromBase64((*json)["tag"].asString(), kTag);

            return tag ? std::optional(Question(what, std::move(*random), std::move(*tag))) : std::nullopt;
        }
    }

    return (*json)["for"].asString() == name(For::Any) ? std::optional(any(std::move(*random))) : std::nullopt;
}

bool Question::meansFleet(std::string_view home) const
{
    return m_for == For::Fleet && !home.empty() && m_tag == tagFor(m_for, m_random, home);
}

bool Question::meansCode(std::string_view hash) const
{
    return m_for == For::Code && !hash.empty() && m_tag == tagFor(m_for, m_random, hash);
}

} // namespace updraft::discover
