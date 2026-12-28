#include "updraft/model/SealedPost.h"

#include "updraft/base/Crypto.h"

namespace updraft
{

using base::Crypto;
using base::Json;

// Two directions, two keys: what one end sent can't be sent back to it as an answer.
std::string SealedPost::askKey(std::string_view shared)
{
    return Crypto::hmacSha256("updraft old line 1: ask", shared);
}

std::string SealedPost::answerKeyFor(std::string_view box, std::string_view shared)
{
    return Crypto::hmacSha256("updraft old line 1: answer " + Crypto::sha256(box), shared);
}

std::optional<SealedPost::Sent> SealedPost::seal(const Request& r, std::string_view mySecret, std::string_view theirKey)
{
    return mySecret.size() == Crypto::kSecretKeyBytes
               ? seal(r, mySecret.substr(32), theirKey, Crypto::agree(mySecret, theirKey))
               : std::nullopt;
}

std::optional<SealedPost::Sent> SealedPost::seal(const Request& r, std::string_view myKey, std::string_view theirKey,
                                                 std::string_view shared)
{
    if (shared.empty())
    {
        return std::nullopt;
    }

    const std::string box = Crypto::lock(
        Json().set("path", r.path).set("authorization", r.authorization).set("body", r.body).dump(), askKey(shared));
    Json json = Json()
                    .set("format", 1)
                    .set("from", Crypto::toBase64(myKey))
                    .set("to", Crypto::toBase64(theirKey))
                    .set("box", Crypto::toBase64(box));
    return Sent
    {
        json.dump(),
        answerKeyFor(box, shared)
    };
}

std::optional<SealedPost::Envelope> SealedPost::parse(std::string_view text, std::string* why)
{
    const auto o = text.size() <= kMaxBytes ? Json::parse(text) : std::nullopt;

    const auto field = [&](const char* name, std::size_t size)
    {
        return o ? Crypto::fromBase64((*o)[name].asString(), size).value_or("") : std::string();
    };

    Envelope envelope
    {
        field("from", Crypto::kPublicKeyBytes),
        field("to", Crypto::kPublicKeyBytes),
        o ? Crypto::fromBase64Up((*o)["box"].asString(), kMaxBytes).value_or("") : std::string()
    };

    if (o && (*o)["format"].integer() == 1 && !envelope.from.empty() && !envelope.to.empty() && !envelope.box.empty())
    {
        return envelope;
    }

    *why = "not a sealed request";

    return std::nullopt;
}

std::optional<SealedPost::Request> SealedPost::open(const Envelope& e, std::string_view shared, std::string* answerKey)
{
    const auto plain = shared.empty() ? std::nullopt : Crypto::unlock(e.box, askKey(shared));
    const auto parsed = plain ? Json::parse(*plain) : std::nullopt;

    if (!parsed || !(*parsed)["path"].isString() || !(*parsed)["body"].isString())
    {
        return std::nullopt;
    }

    *answerKey = answerKeyFor(e.box, shared);

    return Request
    {
        (*parsed)["path"].asString(),
        (*parsed)["authorization"].asString(),
        (*parsed)["body"].asString()
    };
}

std::string SealedPost::answer(const Answer& a, std::string_view answerKey)
{
    const std::string plain = Json()
                                  .set("status", a.status)
                                  .set("body", a.body)
                                  .set("random", Crypto::toBase64(a.random))
                                  .set("run", a.run)
                                  .dump();

    return Json().set("format", 1).set("box", Crypto::toBase64(Crypto::lock(plain, answerKey))).dump();
}

std::optional<SealedPost::Answer> SealedPost::openAnswer(std::string_view text, std::string_view answerKey,
                                                         std::string* why)
{
    const auto fail = [why](const char* what)
    {
        *why = what;

        return std::nullopt;
    };

    const auto o = text.size() <= kMaxBytes ? Json::parse(text) : std::nullopt;
    const auto box =
        o && (*o)["format"].integer() == 1 ? Crypto::fromBase64Up((*o)["box"].asString(), kMaxBytes) : std::nullopt;

    if (!box)
    {
        return fail("not a sealed answer");
    }

    const auto plain = Crypto::unlock(*box, answerKey);
    const auto in = plain ? Json::parse(*plain) : std::nullopt;

    if (!in || !(*in)["status"].integer())
    {
        return fail("the answer is not from the fleet server");
    }

    return Answer
    {
        int((*in)["status"].asInt()),
        (*in)["body"],
        Crypto::fromBase64((*in)["random"].asString(), 32).value_or(""),
        (*in)["run"].asString()
    };
}

} // namespace updraft
