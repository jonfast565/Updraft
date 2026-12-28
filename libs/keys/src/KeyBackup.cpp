#include "updraft/keys/KeyBackup.h"

#include "BackupKeys.h"
#include "updraft/base/Crypto.h"
#include "updraft/base/Fs.h"
#include "updraft/base/Json.h"
#include "updraft/base/Secret.h"
#include "updraft/base/Time.h"
#include "updraft/keys/ApprovalKey.h"
#include "updraft/sealed/SealedBox.h"

#include <algorithm>
#include <cctype>

namespace updraft::keys
{

using base::Crypto;
using base::Fs;
using base::Json;
using sealed::SealedBox;

namespace
{

constexpr const char* kType = "updraft-key-backup";

}

std::string KeyBackup::contents(const std::vector<SavedKey>& keys)
{
    std::vector<std::string> lines;

    for (const SavedKey& k : keys)
    {
        lines.push_back(Crypto::toBase64(k.publicKey) + " " + KeyRing::name(k.state) + "\n");
    }

    std::ranges::sort(lines);

    std::string all;

    for (const std::string& l : lines)
    {
        all += l;
    }

    return Crypto::sha256Hex(all);
}

bool KeyBackup::covers(const KeyRing& ring, const std::string& recoveryKey, const std::string& file)
{
    const auto text = Fs::readFile(file, kMaxBytes);
    const auto parsed = text ? Json::parse(*text) : std::nullopt;

    return parsed && (*parsed)["type"].asString() == kType && (*parsed)["recovery"].asString() == recoveryKey &&
           (*parsed)["contents"].asString() == contents(ring.all()) && !(*parsed)["keys"].asString().empty();
}

std::string KeyBackup::write(KeyRing& ring, const std::string& recoveryKey, const std::string& file)
{
    const auto to = Crypto::fromBase64(recoveryKey, 32);

    if (!to)
    {
        return "There is no recovery code yet.";
    }

    std::string why;
    const auto keys = ring.all(&why);

    if (!why.empty())
    {
        return why;
    }

    Json list = Json::Array{};

    for (const SavedKey& k : keys)
    {
        const auto secret = ring.secretOf(k.publicKey);

        if (!secret.ok())
        {
            return "The backup was not written. " + secret.error;
        }

        list.push(
            Json().set("key", Crypto::toBase64(secret.key)).set("state", KeyRing::name(k.state)).set("added", k.added));
    }

    std::string plain = Json().set("keys", std::move(list)).dump();
    const std::string sealed = SealedBox::seal(*to, plain);

    base::Secret::wipe(plain);

    if (sealed.empty())
    {
        return "The backup could not be sealed.";
    }

    const std::string text = Json()
                                 .set("type", kType)
                                 .set("format", 1)
                                 .set("made", base::Time::toIso(base::Time::now()))
                                 .set("recovery", recoveryKey)
                                 .set("contents", contents(keys))
                                 .set("keys", Crypto::toBase64(sealed))
                                 .dump(2) +
                             "\n";

    if (!Fs::writeFileAtomic(file, text, Fs::Access::Private, &why))
    {
        return "The backup could not be written: " + why;
    }

    const auto back = Fs::readFile(file, kMaxBytes, &why);

    return back && *back == text ? std::string() : "The backup could not be read back: " + file;
}

std::optional<std::vector<KeyRing::Entry>> KeyBackup::open(const std::string& file, const std::string& code,
                                                           std::string* why)
{
    const auto fail = [why](std::string text)
    {
        *why = std::move(text);

        return std::nullopt;
    };

    const auto text = Fs::readFile(file, kMaxBytes, why);

    if (!text)
    {
        return std::nullopt;
    }

    const auto parsed = Json::parse(*text);

    if (!parsed || (*parsed)["type"].asString() != kType || (*parsed)["format"].integer() != 1)
    {
        return fail("That isn't a backup of approval keys.");
    }

    const auto keys = BackupKeys::keysOf(code);

    if (!keys)
    {
        return fail("That isn't a recovery code. Check it for a typo.");
    }

    if (Crypto::toBase64(keys->publicKey) != (*parsed)["recovery"].asString())
    {
        return fail("That code is for another backup.");
    }

    const auto sealed = Crypto::fromBase64Up((*parsed)["keys"].asString(), kMaxBytes);
    auto plain = sealed ? SealedBox::open(*keys, *sealed) : std::nullopt;
    const auto list = plain ? Json::parse(*plain) : std::nullopt;

    if (plain)
    {
        base::Secret::wipe(*plain);
    }

    if (!list || !(*list)["keys"].isArray())
    {
        return fail("The backup is damaged.");
    }

    std::vector<KeyRing::Entry> out;

    for (const Json& j : (*list)["keys"].array())
    {
        const auto key = ApprovalKey::parse(j["key"].asString());
        const std::string& state = j["state"].asString();

        if (!key.ok() || (state != "active" && state != "retired" && state != "next"))
        {
            return fail("The backup is damaged.");
        }

        const State otherState = state == "active" ? State::Active : state == "next" ? State::Next : State::Retired;

        out.push_back({ { ApprovalKey::publicKeyOf(key.key), otherState, j["added"].asString() }, key.key });
    }

    return out;
}

} // namespace updraft::keys
