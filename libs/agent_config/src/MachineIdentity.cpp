#include "updraft/agent_config/MachineIdentity.h"

#include "updraft/base/Crypto.h"
#include "updraft/base/Fs.h"
#include "updraft/base/Secret.h"
#include "updraft/base/Url.h"
#include "updraft/certs/Certificate.h"

#include <chrono>

namespace updraft::agent
{

using base::Crypto;
using base::Fs;
using base::Json;
using base::Secret;
using base::Time;

namespace
{

constexpr std::size_t kMaxFile = 32 * 1024;
constexpr std::size_t kMaxCertificate = 8192;

}

std::string MachineIdentity::secretOf(const Json& v)
{
    return Crypto::fromBase64(v.asString(), Crypto::kSecretKeyBytes).value_or("");
}

bool MachineIdentity::fail(std::string* why, const std::string& text)
{
    if (why)
    {
        *why = text;
    }

    return false;
}

void MachineIdentity::wipe()
{
    for (std::string* key : { &m_key, &m_next, &m_before })
    {
        Secret::wipe(*key);
    }
}

bool MachineIdentity::load(std::string* why)
{
    if (m_run.empty())
    {
        m_run = Crypto::toHex(Crypto::randomBytes(8));
    }

    const std::string file = m_dir + kFile;

    if (!Fs::existsAny(file))
    {
        Secret::wipe(m_key);
        return true;
    }

    auto text = Fs::readFile(file, kMaxFile, why);

    if (!text)
    {
        return false;
    }

    const Json parsed = Json::parse(*text).value_or(Json());

    Secret::wipe(*text);

    if (parsed["format"].integer() != 1)
    {
        return fail(why, file + " is damaged: this machine has to join the fleet again");
    }

    m_machine = parsed["machine"].asString();
    m_realm = parsed["realm"].asString();
    m_key = secretOf(parsed["key"]);
    m_next = secretOf(parsed["next"]);
    m_before = secretOf(parsed["before"]);
    m_certificate = Crypto::fromBase64Up(parsed["certificate"].asString(), kMaxCertificate).value_or("");
    m_made = Time::parseIso(parsed["made"].asString()).value_or(base::TimePoint{});
    return true;
}

bool MachineIdentity::belongsTo(const std::string& machine)
{
    if (!joined() || m_machine == machine)
    {
        return true;
    }

    wipe();
    return false;
}

bool MachineIdentity::save(std::string* why) const
{
    Json json = Json()
                    .set("format", 1)
                    .set("machine", m_machine)
                    .set("realm", m_realm)
                    .set("made", Time::toIso(m_made))
                    .set("certificate", Crypto::toBase64(m_certificate));

    if (!m_key.empty())
    {
        json.set("key", Crypto::toBase64(m_key));
    }

    if (!m_next.empty())
    {
        json.set("next", Crypto::toBase64(m_next));
    }

    if (!m_before.empty())
    {
        json.set("before", Crypto::toBase64(m_before));
    }

    return Fs::writeFileAtomic(m_dir + kFile, json.dump(1) + "\n", Fs::Access::Private, why);
}

std::string MachineIdentity::authorization(const std::string& method, const std::string& url, const std::string& body)
{
    const auto parsedUrl = base::Url::parse(url);

    if (!joined() || !parsedUrl)
    {
        return {};
    }

    MachineProof proof;
    proof.machine = m_machine;
    proof.run = m_run;
    const auto now = std::chrono::duration_cast<std::chrono::milliseconds>(Time::now().time_since_epoch()).count();
    proof.counter = m_counter = std::max<std::int64_t>(m_counter + 1, now);

    return proof.header({ method, parsedUrl->path(), body }, m_realm, m_key);
}

std::string MachineIdentity::sign(DocumentKind kind, std::string_view text) const
{
    const auto signature = Signature::make(kind, text, m_key);

    return signature ? signature->signature : std::string();
}

SealedLetter::Opened MachineIdentity::open(std::string_view about, std::string_view letter) const
{
    const auto now = SealedLetter::open(m_key, about, letter);
    if (now.mine || m_before.empty() || !MachineKey::beforeOpens(m_made, Time::now()))
    {
        return now;
    }

    return SealedLetter::open(m_before, about, letter);
}

std::optional<Json> MachineIdentity::join(const EnrollCode& code, const std::string& machine, std::string* why)
{
    if (m_next.empty() || m_machine != machine)
    {
        m_next = Crypto::generateKeyPair().secretKey;
    }

    m_machine = machine;

    if (!save(why))
    {
        return std::nullopt;
    }

    return code.request(machine, m_next);
}

bool MachineIdentity::accepted(const Json& answer, const std::string& machine, std::string* why)
{
    const std::string& realm = answer["realm"].asString();

    if (realm.empty() || m_next.empty() || machine != m_machine)
    {
        return fail(why, "the server's answer is not valid");
    }

    m_realm = realm;
    return renewed(answer, why);
}

std::optional<Json> MachineIdentity::renewal(base::TimePoint now, std::string* why)
{
    if (!joined() || (m_next.empty() && now < m_made + MachineKey::kRenewAfter))
    {
        return std::nullopt;
    }

    if (m_next.empty())
    {
        m_next = Crypto::generateKeyPair().secretKey;
    }

    if (!save(why))
    {
        return std::nullopt;
    }

    return Json().set("statement", MachineKey::make(m_machine, m_next, m_key));
}

bool MachineIdentity::renewed(const Json& answer, std::string* why)
{
    if (m_next.empty())
    {
        return fail(why, "no key was asked for");
    }

    m_before = std::exchange(m_key, std::exchange(m_next, {}));
    m_made = Time::now();
    m_certificate = Crypto::fromBase64Up(answer["certificate"].asString(), kMaxCertificate).value_or("");
    return save(why);
}

// Only one for the key it has. Whether the server may issue it is for whoever this machine shows it to.
bool MachineIdentity::keepCertificate(const std::string& base64, std::string* why)
{
    const auto der = Crypto::fromBase64Up(base64, kMaxCertificate);

    const auto certificate = der ? certs::Certificate::parse(*der, why) : std::nullopt;
    if (!certificate || certificate->kind() != certs::Certificate::Kind::Machine || certificate->key() != key() ||
        certificate->name() != m_machine)
    {
        return fail(why, "the server sent a certificate that is not this machine's");
    }

    m_certificate = *der;
    return save(why);
}

} // namespace updraft::agent
