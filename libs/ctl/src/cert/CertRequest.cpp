#include "CertRequest.h"

#include "updraft/base/Crypto.h"
#include "updraft/base/Fs.h"
#include "updraft/keys/ApprovalKey.h"
#include "updraft/keys/KeyRing.h"
#include "updraft/keys/KnownFleet.h"
#include "updraft/model/KeyFingerprint.h"

#include <optional>
#include <string>

using namespace updraft;
using base::Crypto;
using base::Fs;
using certs::Renewal;
using keys::KeyRing;
using keys::KnownFleet;
using keys::ApprovalKey;

int CertRequest::run() const
{
    const std::string id = word(1);
    const std::string out = m_p.isSet("out") ? m_p.value("out") : id + ".csr";

    if (!Account::validId(id))
    {
        return bad("request needs an account's id: lower-case letters, digits, '-', '_' and '.'");
    }

    std::string why;
    const auto key = ownKey(&why);

    if (!key)
    {
        return fail(why);
    }

    // Signed with the key this account has now, if there is one: that lets it be granted with many others.
    const auto present = m_p.isSet("key-out") ? std::nullopt : KeyRing::shared().approver();
    const auto mine = present ? KnownFleet::shared().holder(present->publicKey) : std::nullopt;
    const std::string proof =
        mine && mine->id == id ? KeyRing::shared().secretOf(present->publicKey).key : std::string();
    const std::string text = Renewal::make(id, *key, proof);

    if (text.empty())
    {
        return fail("the request could not be made");
    }

    const bool leaves = m_place.onServer();

    if (leaves && !(why = m_place.leave(text)).empty())
    {
        return fail(why);
    }

    if ((!leaves || m_p.isSet("out")) && !Fs::writeFileAtomic(out, text, Fs::Access::KeepOrShared, &why))
    {
        return fail(why);
    }

    const std::string fingerprint = KeyFingerprint::of(ApprovalKey::publicKeyOf(*key));

    m_w.out << (leaves ? "left a request with " + m_p.value("server") : "wrote " + out) << " for key "
            << KeyFingerprint::shortForm(fingerprint) << ". It holds no secret"
            << (leaves ? "\n" : ": give it to whoever has the root\n")
            << (proof.empty() ? "whoever has the root asks you for this fingerprint: " + fingerprint + "\n" : "")
            << "the private key is in " << (m_p.isSet("key-out") ? m_p.value("key-out") : KeyRing::shared().where())
            << "\n";
    return kOk;
}

// The key a request is for: a file's, a new one in this computer's store, or the one saved that waits already.
std::optional<std::string> CertRequest::ownKey(std::string* why) const
{
    const auto pair = Crypto::generateKeyPair();

    if (m_p.isSet("key-out"))
    {
        if (Fs::existsAny(m_p.value("key-out")))
        {
            *why = m_p.value("key-out") + " is there already; it is left as it is";

            return std::nullopt;
        }

        return Fs::writeFileAtomic(m_p.value("key-out"), Crypto::toBase64(pair.secretKey) + "\n", Fs::Access::Private,
                                   why)
                   ? std::optional(pair.secretKey)
                   : std::nullopt;
    }

    KeyRing& ring = KeyRing::shared();

    if (!ring.lasting())
    {
        *why = "this computer has no secret store for the key: say where to write it with --key-out FILE";

        return std::nullopt;
    }

    // Asked again before there was a certificate: the same key, so that a request on its way stays good.
    const auto active = ring.approver();

    const auto next = ring.next();
    const auto waits = next ? next : active && !KnownFleet::shared().holder(active->publicKey) ? active : std::nullopt;
    if (waits)
    {
        auto secret = ring.secretOf(waits->publicKey);

        if (!secret.ok())
        {
            *why = secret.error;
        }

        return secret.ok() ? std::optional(secret.key) : std::nullopt;
    }

    const bool saved = active ? ring.addNext(pair.secretKey, why) : ring.add(pair.secretKey, why);

    return saved ? std::optional(pair.secretKey) : std::nullopt;
}
