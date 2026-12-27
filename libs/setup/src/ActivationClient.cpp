#include "updraft/setup/ActivationClient.h"

#include "updraft/setup/ActivationOutcome.h"

#include "updraft/base/Crypto.h"
#include "updraft/base/Json.h"
#include "updraft/base/Platform.h"
#include "updraft/base/Text.h"
#include "updraft/base/Url.h"
#include "updraft/io/EventLoop.h"
#include "updraft/io_curl/CurlHttpClient.h"
#include "updraft/model/CarriedProof.h"
#include "updraft/model/Right.h"
#include "updraft/uds/SystemRules.h"

#include <charconv>

namespace updraft::setup
{

using base::Crypto;
using base::Json;
using base::Text;

namespace
{

constexpr std::size_t kMaxAnswer = CarriedProof::kMaxBytes;

} // namespace

bool ActivationClient::allowedUrl(const std::string& text)
{
    const auto u = base::Url::parse(text);

    if (!u || u->host().empty())
    {
        return false;
    }

    const bool local = u->host() == "localhost" || u->host() == "127.0.0.1";
    return u->scheme() == "https" || (u->scheme() == "http" && local);
}

// Server text shown to the user: one line, no control characters, bounded (300 UTF-16 units).
std::string ActivationClient::cleanMessage(const std::string& s)
{
    std::u16string in = Text::toUtf16(s);

    for (char16_t& c : in)
    {
        if (c < 0x20 || (c >= 0x7F && c <= 0x9F))
        {
            c = u' ';
        }
    }

    // runs of white space become one space; none at either end
    std::u16string out;

    bool space = false;
    for (const char16_t c : in)
    {
        if (Text::isUnicodeSpace(c))
        {
            space = !out.empty();
            continue;
        }

        if (space)
        {
            out += u' ';
        }

        space = false;
        out += c;
    }

    return out.size() > 300 ? Text::fromUtf16(out.substr(0, 300)) + "…" : Text::fromUtf16(out);
}

ActivationOutcome ActivationClient::outcome(ActivationOutcome::Status st, const std::string& message)
{
    ActivationOutcome o;
    o.status = st;
    o.message = message;
    return o;
}

// A JSON number as the value text the script gets: six significant digits (Qt's number format), whatever the C locale.
std::string ActivationClient::numberText(double d)
{
    char buf[64];
    const auto r = std::to_chars(buf, buf + sizeof buf, d, std::chars_format::general, 6);
    return std::string(buf, r.ptr);
}

ActivationClient::ActivationClient(io::HttpClient& http)
    : m_http(http)
{}

ActivationClient::~ActivationClient()
{
    if (auto call = std::move(m_call))
    {
        call->abort();
    }
}

std::string ActivationClient::machineIdFor(const std::string& product)
{
    return Crypto::sha256Hex(base::Platform::machineId() + "|" + product);
}

std::string ActivationClient::keyHash(const std::string& key)
{
    return Crypto::sha256Hex(Text::trimmedUnicode(key));
}

std::string ActivationClient::maskKey(const std::string& key)
{
    const std::u16string k = Text::toUtf16(Text::trimmedUnicode(key));

    if (k.size() < 12)
    {
        return "••••";
    }

    return Text::fromUtf16(k.substr(0, 4)) + "…" + Text::fromUtf16(k.substr(k.size() - 4));
}

std::string ActivationClient::requestBody(const Request& r, const std::string& nonce)
{
    Json body = Json::Object{};
    body.set("product", r.product).set("machine_id", machineIdFor(r.product)).set("nonce", nonce);

    if (r.deactivate)
    {
        return body.set("key_sha256", r.keySha256).dump();
    }

    return body.set("version", r.version)
        .set("key", Text::trimmedUnicode(r.key))
        .set("platform", r.platform)
        .set("language", r.language)
        .dump();
}

void ActivationClient::start(const Request& r, std::function<void(const ActivationOutcome&)> done)
{
    if (auto call = std::move(m_call))
    {
        call->abort();
    }

    m_req = r;
    m_done = std::move(done);

    if (!allowedUrl(r.url))
    {
        finish(outcome(ActivationOutcome::Unreachable, "The activation address must use https."));
        return;
    }

    m_nonce = Crypto::toHex(Crypto::randomBytes(16));
    io::HttpRequest req;
    req.method = "POST";
    req.url = base::Url::parse(r.url)->toString();
    req.setHeader("Content-Type", "application/json");
    req.setHeader("User-Agent", "updraft-setup");
    req.timeoutMs = r.timeoutSec * 1000;
    req.body = requestBody(r, m_nonce); // never followed elsewhere: the backends do not redirect
    m_answer = Answer{};
    io::HttpClient::Handlers h;
    h.onResponse = [this](const io::HttpResponse& resp)
    {
        m_answer.head = resp;
        return true;
    };

    h.onData = [this](std::string_view chunk)
    {
        m_answer.body.append(chunk);
        m_answer.tooLarge = m_answer.body.size() > kMaxAnswer;
        return !m_answer.tooLarge;
    };

    h.onDone = [this](const base::Error* e)
    {
        const auto call = std::move(m_call);
        finish(evaluate(e, call && call->timedOut()));
    };

    m_call = m_http.send(std::move(req), std::move(h));
}

ActivationOutcome ActivationClient::evaluate(const base::Error* error, bool timedOut) const
{
    const int status = m_answer.head.status;

    if (timedOut)
    {
        return outcome(ActivationOutcome::Unreachable, "The activation server did not answer in time.");
    }

    if (status >= 300 && status < 400)
    {
        return outcome(ActivationOutcome::Unreachable, "The activation server sent the request elsewhere (HTTP " +
                                                           std::to_string(status) + "); not followed.");
    }

    if (status >= 400)
    {
        return outcome(ActivationOutcome::Unreachable,
                       "The activation server reported an error (HTTP " + std::to_string(status) + ").");
    }

    if (m_answer.tooLarge)
    {
        return outcome(ActivationOutcome::Untrusted, "The activation server's answer is too large.");
    }

    if (error || status == 0)
    {
        return outcome(ActivationOutcome::Unreachable,
                       "Couldn't reach the activation server: " + (error ? error->message : std::string()));
    }

    if (m_req.rootKey.empty())
    {
        return evaluateBody(m_req, m_nonce, CarriedProof::textOf(m_answer.body));
    }

    std::string why;
    const auto proof =
        CarriedProof::check(DocumentKind::Activation, Right::kActivation, m_answer.body, m_req.rootKey, &why);

    if (!proof)
    {
        return outcome(ActivationOutcome::Untrusted,
                       "The activation server's answer is not approved by the publisher (" + why + ").");
    }

    return evaluateBody(m_req, m_nonce, proof->text);
}

ActivationOutcome ActivationClient::evaluateBody(const Request& r, const std::string& nonce, const std::string& text)
{
    const auto doc = Json::parse(text);

    if (!doc || !doc->isObject() || !(*doc)["ok"].isBool())
    {
        return outcome(ActivationOutcome::Untrusted, "The activation server's answer could not be read.");
    }

    const Json& o = *doc;

    if (!o["nonce"].isString() || o["nonce"].asString() != nonce)
    {
        return outcome(ActivationOutcome::Untrusted, "The activation server's answer does not belong to this request.");
    }

    const std::string message = cleanMessage(o["message"].isString() ? o["message"].asString() : std::string());

    if (!o["ok"].asBool())
    {
        return outcome(ActivationOutcome::Refused, message.empty() ? "The license key was not accepted." : message);
    }

    ActivationOutcome ok = outcome(ActivationOutcome::Approved, message);

    if (!o["values"].isObject())
    {
        return ok;
    }

    for (const auto& [key, value] : o["values"].object())
    {
        const std::string name = Text::upperUnicode(key);

        if (std::ranges::find(r.outVars, name) == r.outVars.end())
        {
            continue; // only what the script asked for
        }

        const std::string v = value.isNumber()   ? numberText(value.asNumber())
                              : value.isString() ? value.asString()
                                                 : std::string();

        if (uds::SystemRules::hasControlChars(v) || Text::utf16Length(v) > 4096)
        {
            return outcome(ActivationOutcome::Untrusted,
                           "The activation server sent an unusable value for " + name + ".");
        }

        ok.values[name] = v;
    }

    return ok;
}

void ActivationClient::finish(const ActivationOutcome& o)
{
    auto done = std::move(m_done);
    m_done = nullptr;

    if (done)
    {
        done(o);
    }
}

ActivationOutcome ActivationClient::run(const Request& r)
{
    io::EventLoop loop;
    io::CurlHttpClient http(loop);
    ActivationClient c(http);
    ActivationOutcome result;
    bool finished = false;
    const auto done = [&](const ActivationOutcome& o)
    {
        result = o;
        finished = true;
        loop.stop();
    };

    c.start(r, done);

    if (!finished)
    {
        loop.run();
    }

    return result;
}

} // namespace updraft::setup
