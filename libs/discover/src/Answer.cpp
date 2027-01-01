#include "updraft/discover/Answer.h"

#include "updraft/base/Crypto.h"
#include "updraft/base/Json.h"
#include "updraft/base/Text.h"
#include "updraft/model/KeyFingerprint.h"
#include "updraft/model/Signature.h"

#include <algorithm>
#include <utility>

namespace updraft::discover
{

using base::Crypto;
using base::Json;

namespace
{

constexpr std::size_t kProof = 32;

}

// What another computer says is its name goes on one line of a window.
bool Answer::isName(const std::string& name)
{
    const auto isControl = [](unsigned char c)
    {
        return c < 0x20 || c == 0x7f;
    };

    return name.size() <= Answer::kMaxName && base::Text::sanitizeUtf8(name) == name &&
           std::ranges::none_of(name, isControl);
}

std::string Answer::codeProof(std::string_view statement, std::string_view codeHash)
{
    return Crypto::hmacSha256("updraft-found-code-v1\n" + std::string(statement), codeHash);
}

std::string Answer::make(const Question& to, const About& about, std::string_view secretKey, std::string_view codeHash)
{
    const std::string statement = about.place.toJson()
                                      .set("format", 1)
                                      .set("random", Crypto::toBase64(to.random()))
                                      .set("fleet", about.fleet)
                                      .set("name", about.name)
                                      .dump();
    const auto signature = Signature::make(DocumentKind::Address, statement, secretKey);

    if (!signature)
    {
        return {};
    }

    Json json = Json()
                    .set("statement", Crypto::toBase64(statement))
                    .set("key", Crypto::toBase64(secretKey.substr(Crypto::kSecretKeyBytes - Crypto::kPublicKeyBytes)))
                    .set("signature", Crypto::toBase64(signature->signature));

    if (!codeHash.empty())
    {
        json.set("code", Crypto::toBase64(codeProof(statement, codeHash)));
    }

    std::string text = json.dump();

    return text.size() <= Question::kBytes ? text : std::string();
}

std::optional<Answer> Answer::parse(std::string_view text)
{
    const auto json = text.size() <= Question::kBytes ? Json::parse(text) : std::nullopt;

    if (!json || !json->isObject())
    {
        return std::nullopt;
    }

    const auto statement = Crypto::fromBase64Up((*json)["statement"].asString(), Question::kBytes);
    const auto key = Crypto::fromBase64((*json)["key"].asString(), Crypto::kPublicKeyBytes);

    const auto signature = Crypto::fromBase64((*json)["signature"].asString(), Crypto::kSignatureBytes);
    if (!statement || !key || !signature ||
        !Signature{ KeyFingerprint::of(*key), *signature }.verify(DocumentKind::Address, *statement, *key))
    {
        return std::nullopt;
    }

    const auto said = Json::parse(*statement);

    if (!said || !said->isObject() || (*said)["format"].integer() != 1)
    {
        return std::nullopt;
    }

    const auto random = Crypto::fromBase64((*said)["random"].asString(), Question::kRandom);
    auto place = Place::read(*said);
    Answer answer;
    answer.m_about.fleet = (*said)["fleet"].asString();
    answer.m_about.name = (*said)["name"].asString();

    if (!random || !place || !KeyFingerprint::valid(answer.m_about.fleet) || !isName(answer.m_about.name))
    {
        return std::nullopt;
    }

    answer.m_about.place = std::move(*place);
    answer.m_random = *random;
    answer.m_statement = *statement;
    answer.m_key = *key;
    answer.m_code = Crypto::fromBase64((*json)["code"].asString(), kProof).value_or(std::string());
    answer.m_text = text;
    return answer;
}

bool Answer::isTo(const Question& question) const
{
    return m_random == question.random();
}

bool Answer::knows(std::string_view codeHash) const
{
    return !codeHash.empty() && m_code == codeProof(m_statement, codeHash);
}

std::string Answer::problem(const Trust& trust, std::string_view machine, base::TimePoint now) const
{
    if (trust.home().empty() || m_about.fleet != KeyFingerprint::of(trust.home()))
    {
        return "that is another fleet's server";
    }

    return trust.serverProblem(m_key, machine, now);
}

} // namespace updraft::discover
