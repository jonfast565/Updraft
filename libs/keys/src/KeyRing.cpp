#include "updraft/keys/KeyRing.h"
#include "updraft/keys/SigningKey.h"

#include "updraft/base/AppPaths.h"
#include "updraft/base/Crypto.h"
#include "updraft/base/Fs.h"
#include "updraft/base/Json.h"
#include "updraft/base/Secret.h"
#include "updraft/base/Time.h"

#include <algorithm>

namespace updraft::keys {

using base::Crypto;
using base::Fs;
using base::Json;

namespace {
constexpr std::size_t kMaxIndex = 256 * 1024;
std::unique_ptr<KeyRing> &current()
{
    static std::unique_ptr<KeyRing> ring = std::make_unique<KeyRing>(std::make_shared<secret_store::MemoryStore>(), std::string());
    return ring;
}
} // namespace

KeyRing::KeyRing(std::shared_ptr<secret_store::SecretStore> store, std::string file) : m_store(std::move(store)), m_file(std::move(file)) {}

KeyRing::~KeyRing()
{
    for (auto &[id, key] : m_loaded) base::Secret::wipe(key);
}

KeyRing &KeyRing::shared() { return *current(); }
void KeyRing::use(std::unique_ptr<KeyRing> ring) { current() = std::move(ring); }
std::string KeyRing::systemFile() { return base::AppPaths::userDataHome() + "/updraft-fleet/signing-keys.json"; }

void KeyRing::useSystem()
{
    std::shared_ptr<secret_store::SecretStore> store = secret_store::SecretStore::system();
    const std::string file = store->persistent() ? systemFile() : std::string();   // a list of keys that are gone tomorrow helps nobody
    use(std::make_unique<KeyRing>(std::move(store), file));
}

const char *KeyRing::name(Role role) { return role == Role::Commands ? "commands" : "releases"; }

std::optional<Role> KeyRing::role(std::string_view name)
{
    for (const Role r : {Role::Commands, Role::Releases}) if (name == KeyRing::name(r)) return r;
    return std::nullopt;
}

std::string KeyRing::entry(const std::string &publicKey) { return "signing key " + Crypto::toBase64(publicKey); }

// ---- the index -------------------------------------------------------------------------------------------------------

// No file is no keys. One that does not read whole is a problem, and is never written over.
std::optional<std::vector<SavedKey>> KeyRing::readIndex(std::string *why) const
{
    const auto bad = [&](const std::string &reason) { if (why) *why = "The list of saved keys can't be read (" + reason + "): " + m_file; return std::nullopt; };
    std::string text = m_text;
    if (!m_file.empty()) {
        if (!Fs::existsAny(m_file)) return std::vector<SavedKey>();
        std::string reason;
        const auto bytes = Fs::readFile(m_file, kMaxIndex, &reason);
        if (!bytes) return bad(reason);
        text = *bytes;
    }
    if (text.empty()) return m_file.empty() ? std::optional(std::vector<SavedKey>()) : bad("it is empty");
    const auto o = Json::parse(text);
    if (!o || !(*o)["keys"].isArray()) return bad("not a list of keys");
    std::vector<SavedKey> keys;
    for (const Json &j : (*o)["keys"].array()) {
        const auto pub = Crypto::fromBase64(j["public_key"].asString(), Crypto::kPublicKeyBytes);
        const auto role = KeyRing::role(j["role"].asString());
        const std::string &state = j["state"].asString();
        if (!pub || !role || (state != "active" && state != "retired")) return bad("an entry is damaged");
        keys.push_back({*pub, *role, state == "active" ? State::Active : State::Retired, j["added"].asString()});
    }
    return keys;
}

bool KeyRing::writeIndex(const std::vector<SavedKey> &keys, std::string *why)
{
    Json list = Json::Array{};
    for (const SavedKey &k : keys)
        list.push(Json().set("public_key", Crypto::toBase64(k.publicKey)).set("role", name(k.role)).set("state", k.state == State::Active ? "active" : "retired").set("added", k.added));
    const std::string text = Json().set("keys", std::move(list)).dump(2) + "\n";
    if (m_file.empty()) { m_text = text; return true; }
    std::string reason;
    if (Fs::makeDirs(Fs::utf8(Fs::path(m_file).parent_path()), &reason) && Fs::writeFileAtomic(m_file, text, Fs::Access::Private, &reason)) return true;
    *why = "The list of saved keys can't be written: " + reason;
    return false;
}

std::vector<SavedKey> KeyRing::all(std::string *problem) const
{
    const std::lock_guard lock(m_mutex);
    return readIndex(problem).value_or(std::vector<SavedKey>());
}

std::optional<SavedKey> KeyRing::signer(Role role) const
{
    std::optional<SavedKey> commands;
    for (const SavedKey &k : all()) {
        if (k.state != State::Active) continue;
        if (k.role == role) return k;
        if (k.role == Role::Commands) commands = k;
    }
    return commands;   // never the other way round: a releases key was not given to send commands with
}

// ---- the secrets -----------------------------------------------------------------------------------------------------

KeyRing::Loaded KeyRing::load(const SavedKey &k)
{
    if (const auto it = m_loaded.find(k.publicKey); it != m_loaded.end()) return {it->second, {}};
    if (const auto it = m_failed.find(k.publicKey); it != m_failed.end()) return it->second;
    const auto failed = [&](const std::string &why, bool refused = false) { return m_failed[k.publicKey] = Loaded{{}, why, refused}; };
    auto answer = m_store->read(entry(k.publicKey));
    if (answer.refused) return failed("The saved signing key was refused by " + m_store->describe() + ".", true);
    if (!answer.secret) return failed("The saved signing key is no longer in " + m_store->describe() + ". Save it again.");
    auto key = SigningKey::parse(*answer.secret);
    base::Secret::wipe(*answer.secret);
    if (!key.ok() || SigningKey::publicKeyOf(key.key) != k.publicKey) return failed("The saved signing key is damaged. Save it again.");
    m_loaded[k.publicKey] = key.key;
    return {key.key, {}};
}

KeyRing::Loaded KeyRing::signingKey(Role role)
{
    const std::lock_guard lock(m_mutex);
    std::string why;
    if (!readIndex(&why)) return {{}, why};
    const auto k = signer(role);
    return k ? load(*k) : Loaded{{}, "No signing key is saved on this computer."};
}

std::vector<std::string> KeyRing::openingKeys(std::string *problem)
{
    const std::lock_guard lock(m_mutex);
    std::vector<std::string> out;
    for (const SavedKey &k : all(problem)) {
        Loaded l = load(k);
        if (!l.ok()) { if (problem) *problem = l.error; }
        else if (std::find(out.begin(), out.end(), l.key) == out.end()) out.push_back(std::move(l.key));
    }
    return out;
}

std::string KeyRing::problem(Role role) const
{
    const std::lock_guard lock(m_mutex);
    const auto k = signer(role);
    const auto it = k ? m_failed.find(k->publicKey) : m_failed.end();
    return it == m_failed.end() ? std::string() : it->second.error;
}

void KeyRing::askAgain()
{
    const std::lock_guard lock(m_mutex);
    m_failed.clear();
}

// ---- saving and removing ---------------------------------------------------------------------------------------------

// The secret goes in before the list names it, so a crash in between leaves at worst a secret that nothing uses. It goes out
// before the list drops it: what is no longer listed is really gone.
bool KeyRing::add(const std::string &key, Role role, std::string *why)
{
    const std::lock_guard lock(m_mutex);
    const std::string pub = SigningKey::publicKeyOf(key);
    if (pub.empty()) { *why = "That isn't an Ed25519 secret key."; return false; }
    auto keys = readIndex(why);
    if (!keys) return false;
    if (!m_store->keep(entry(pub), Crypto::toBase64(key), "Updraft signing key")) { *why = "The key could not be saved in " + m_store->describe() + "."; return false; }
    std::string added = base::Time::toIso(base::Time::now());
    std::erase_if(*keys, [&](const SavedKey &k) {
        if (k.publicKey != pub || k.role != role) return false;
        added = k.added;   // saved again: as old as it was
        return true;
    });
    for (SavedKey &k : *keys) if (k.role == role) k.state = State::Retired;
    keys->push_back({pub, role, State::Active, added});
    if (!writeIndex(*keys, why)) return false;
    m_failed.erase(pub);
    m_loaded[pub] = key;
    return true;
}

bool KeyRing::remove(const std::string &publicKey, std::string *why)
{
    const std::lock_guard lock(m_mutex);
    auto keys = readIndex(why);
    if (!keys) return false;
    if (std::erase_if(*keys, [&](const SavedKey &k) { return k.publicKey == publicKey; }) == 0) { *why = "That key is not saved here."; return false; }
    if (!m_store->remove(entry(publicKey))) { *why = "The key could not be removed from " + m_store->describe() + "."; return false; }   // still listed, so it can be tried again
    if (!writeIndex(*keys, why)) return false;
    if (const auto it = m_loaded.find(publicKey); it != m_loaded.end()) { base::Secret::wipe(it->second); m_loaded.erase(it); }
    m_failed.erase(publicKey);
    return true;
}

} // namespace updraft::keys
