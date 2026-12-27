#include "updraft/keys/KeyRing.h"
#include "updraft/keys/ApprovalKey.h"

#include "updraft/base/AppPaths.h"
#include "updraft/base/Crypto.h"
#include "updraft/base/Fs.h"
#include "updraft/base/Json.h"
#include "updraft/base/Secret.h"
#include "updraft/base/Time.h"
#include "updraft/model/Signatures.h"

#include <algorithm>

namespace updraft::keys
{

using base::Crypto;
using base::Fs;
using base::Json;

namespace
{

constexpr std::size_t kMaxIndex = 256 * 1024;

std::unique_ptr<KeyRing>& current()
{
    static std::unique_ptr<KeyRing> ring =
        std::make_unique<KeyRing>(std::make_shared<secret_store::MemoryStore>(), std::string());
    return ring;
}

} // namespace

KeyRing::KeyRing(std::shared_ptr<secret_store::SecretStore> store, std::string file)
    : m_store(std::move(store)),
      m_file(std::move(file))
{}

KeyRing::~KeyRing()
{
    for (auto& [id, key] : m_loaded)
    {
        base::Secret::wipe(key);
    }

    for (auto& [api, token] : m_tokens)
    {
        base::Secret::wipe(token);
    }
}

KeyRing& KeyRing::shared()
{
    return *current();
}

void KeyRing::use(std::unique_ptr<KeyRing> ring)
{
    current() = std::move(ring);
}

std::string KeyRing::systemFile()
{
    return base::AppPaths::userDataHome() + "/updraft-fleet/signing-keys.json";
}

void KeyRing::useSystem()
{
    std::shared_ptr<secret_store::SecretStore> store = secret_store::SecretStore::system();
    const std::string file =
        store->persistent() ? systemFile() : std::string(); // a list of keys that are gone tomorrow helps nobody
    use(std::make_unique<KeyRing>(std::move(store), file));
}

const char* KeyRing::name(State state)
{
    return state == State::Active ? "active" : state == State::Retired ? "retired" : "next";
}

std::string KeyRing::entry(const std::string& publicKey)
{
    return "signing key " + Crypto::toBase64(publicKey);
}

// ---- the index -------------------------------------------------------------------------------------------------------

// No file is no keys. One that does not read whole is a problem, and is never written over.
std::optional<KeyRing::Index> KeyRing::readIndex(std::string* why) const
{
    const auto bad = [&](const std::string& reason)
    {
        if (why)
        {
            *why = "The list of saved keys can't be read (" + reason + "): " + m_file;
        }

        return std::nullopt;
    };

    std::string text = m_text;

    if (!m_file.empty())
    {
        if (!Fs::existsAny(m_file))
        {
            return Index();
        }

        std::string reason;
        const auto bytes = Fs::readFile(m_file, kMaxIndex, &reason);

        if (!bytes)
        {
            return bad(reason);
        }

        text = *bytes;
    }

    if (text.empty())
    {
        return m_file.empty() ? std::optional(Index()) : bad("it is empty");
    }

    const auto o = Json::parse(text);

    if (!o || !(*o)["keys"].isArray())
    {
        return bad("not a list of keys");
    }

    Index index;

    for (const Json& j : (*o)["keys"].array())
    {
        const auto pub = Crypto::fromBase64(j["public_key"].asString(), Crypto::kPublicKeyBytes);
        const std::string& state = j["state"].asString();

        if (!pub || (state != "active" && state != "retired" && state != "next"))
        {
            return bad("an entry is damaged");
        }

        index.keys.push_back(
        {
            *pub,
            state == "active" ? State::Active
            : state == "next" ? State::Next
                              : State::Retired,
            j["added"].asString()
        });
    }

    for (const Json& api : (*o)["github"].array())
    {
        index.github.push_back(api.asString());
    }

    if (const std::string& root = (*o)["root"].asString(); !root.empty())
    {
        const auto pub = Crypto::fromBase64(root, Crypto::kPublicKeyBytes);

        if (!pub)
        {
            return bad("an entry is damaged");
        }

        index.root = *pub;
        index.rootSaved = (*o)["root_saved"].asString();
        index.rootCopied = (*o)["root_copied"].asBool();
    }

    return index;
}

bool KeyRing::writeIndex(const Index& index, std::string* why)
{
    Json list = Json::Array{}, github = Json::Array{};

    for (const std::string& api : index.github)
    {
        github.push(api);
    }

    for (const SavedKey& k : index.keys)
    {
        list.push(
            Json().set("public_key", Crypto::toBase64(k.publicKey)).set("state", name(k.state)).set("added", k.added));
    }

    Json all = Json().set("keys", std::move(list)).set("github", std::move(github));

    if (!index.root.empty())
    {
        all.set("root", Crypto::toBase64(index.root))
            .set("root_saved", index.rootSaved)
            .set("root_copied", index.rootCopied);
    }

    const std::string text = all.dump(2) + "\n";

    if (m_file.empty())
    {
        m_text = text;
        return true;
    }

    std::string reason;

    if (Fs::makeDirs(Fs::utf8(Fs::path(m_file).parent_path()), &reason) &&
        Fs::writeFileAtomic(m_file, text, Fs::Access::Private, &reason))
    {
        return true;
    }

    *why = "The list of saved keys can't be written: " + reason;
    return false;
}

std::vector<SavedKey> KeyRing::all(std::string* problem) const
{
    const std::lock_guard lock(m_mutex);
    return readIndex(problem).value_or(Index()).keys;
}

std::optional<SavedKey> KeyRing::approver() const
{
    for (const SavedKey& k : all())
    {
        if (k.state == State::Active)
        {
            return k;
        }
    }

    return std::nullopt;
}

// ---- the secrets -----------------------------------------------------------------------------------------------------

KeyRing::Loaded KeyRing::load(const SavedKey& k)
{
    if (const auto it = m_loaded.find(k.publicKey); it != m_loaded.end())
    {
        return { it->second, {} };
    }

    if (const auto it = m_failed.find(k.publicKey); it != m_failed.end())
    {
        return it->second;
    }

    const auto failed = [&](const std::string& why, bool refused = false)
    {
        return m_failed[k.publicKey] = Loaded
        {
            {},
            why,
            refused
        };
    };

    auto answer = m_store->read(entry(k.publicKey));

    if (answer.refused)
    {
        return failed("The saved approval key was refused by " + m_store->describe() + ".", true);
    }

    if (!answer.secret)
    {
        return failed("The saved approval key is no longer in " + m_store->describe() + ". Save it again.");
    }

    auto key = ApprovalKey::parse(*answer.secret);
    base::Secret::wipe(*answer.secret);

    if (!key.ok() || ApprovalKey::publicKeyOf(key.key) != k.publicKey)
    {
        return failed("The saved approval key is damaged. Save it again.");
    }

    m_loaded[k.publicKey] = key.key;
    return { key.key, {} };
}

KeyRing::Loaded KeyRing::approvalKey()
{
    const std::lock_guard lock(m_mutex);

    std::string why;
    if (!readIndex(&why))
    {
        return { {}, why };
    }

    const auto k = approver();
    return k ? load(*k) : Loaded{ {}, "No approval key is saved on this computer." };
}

std::vector<std::string> KeyRing::openingKeys(std::string* problem)
{
    const std::lock_guard lock(m_mutex);
    std::vector<std::string> out;

    for (const SavedKey& k : all(problem))
    {
        Loaded l = load(k);
        if (!l.ok())
        {
            if (problem)
            {
                *problem = l.error;
            }
        }
        else if (std::find(out.begin(), out.end(), l.key) == out.end())
        {
            out.push_back(std::move(l.key));
        }
    }

    return out;
}

std::string KeyRing::problem() const
{
    const std::lock_guard lock(m_mutex);
    const auto k = approver();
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
bool KeyRing::add(const std::string& key, std::string* why)
{
    const std::lock_guard lock(m_mutex);
    const std::string pub = ApprovalKey::publicKeyOf(key);

    if (pub.empty())
    {
        *why = "That isn't an Ed25519 secret key.";
        return false;
    }

    auto index = readIndex(why);

    if (!index)
    {
        return false;
    }

    std::vector<SavedKey>& keys = index->keys;

    if (!store(key, why))
    {
        return false;
    }

    std::string added = base::Time::toIso(base::Time::now());
    std::erase_if(keys,
                  [&](const SavedKey& k)
                  {
                      if (k.publicKey != pub)
                      {
                          return false;
                      }

                      added = k.added; // saved again: as old as it was
                      return true;
                  });

    for (SavedKey& k : keys)
    {
        if (k.state == State::Active)
        {
            k.state = State::Retired;
        }
    }

    keys.push_back({ pub, State::Active, added });

    if (!writeIndex(*index, why))
    {
        return false;
    }

    m_failed.erase(pub);
    m_loaded[pub] = key;
    return true;
}

bool KeyRing::store(const std::string& key, std::string* why)
{
    if (m_store->keep(entry(ApprovalKey::publicKeyOf(key)), Crypto::toBase64(key), "Updraft approval key"))
    {
        return true;
    }

    *why = "The key could not be saved in " + m_store->describe() + ".";
    return false;
}

// ---- two at a time ---------------------------------------------------------------------------------------------------

std::optional<SavedKey> KeyRing::next() const
{
    for (const SavedKey& k : all())
    {
        if (k.state == State::Next)
        {
            return k;
        }
    }

    return std::nullopt;
}

bool KeyRing::addNext(const std::string& key, std::string* why)
{
    const std::lock_guard lock(m_mutex);
    const std::string pub = ApprovalKey::publicKeyOf(key);
    auto index = readIndex(why);

    if (!index)
    {
        return false;
    }

    if (pub.empty())
    {
        *why = "That isn't an Ed25519 secret key.";
        return false;
    }

    if (std::any_of(index->keys.begin(), index->keys.end(),
                    [&](const SavedKey& k)
                    {
                        return k.publicKey == pub || k.state == State::Next;
                    }))
    {
        *why = "There is a next key already.";
        return false;
    }

    if (!store(key, why))
    {
        return false;
    }

    index->keys.push_back({ pub, State::Next, base::Time::toIso(base::Time::now()) });

    if (!writeIndex(*index, why))
    {
        return false;
    }

    m_loaded[pub] = key;
    return true;
}

bool KeyRing::activateNext(std::string* why)
{
    const std::lock_guard lock(m_mutex);
    auto index = readIndex(why);

    if (!index)
    {
        return false;
    }

    const auto next = std::find_if(index->keys.begin(), index->keys.end(),
                                   [](const SavedKey& k)
                                   {
                                       return k.state == State::Next;
                                   });

    if (next == index->keys.end())
    {
        *why = "There is no next key.";
        return false;
    }

    for (SavedKey& k : index->keys)
    {
        if (k.state == State::Active)
        {
            k.state = State::Retired;
        }
    }

    next->state = State::Active;
    return writeIndex(*index, why);
}

KeyRing::Loaded KeyRing::secretOf(const std::string& publicKey)
{
    const std::lock_guard lock(m_mutex);

    for (const SavedKey& k : all())
    {
        if (k.publicKey == publicKey)
        {
            return load(k);
        }
    }

    return { {}, "That key is not saved here." };
}

std::optional<int> KeyRing::restore(const std::vector<Entry>& entries, std::string* why)
{
    const std::lock_guard lock(m_mutex);
    auto index = readIndex(why);

    if (!index)
    {
        return std::nullopt;
    }

    int added = 0;

    for (const Entry& e : entries)
    {
        const auto& keys = index->keys;

        if (std::any_of(keys.begin(), keys.end(),
                        [&](const SavedKey& k)
                        {
                            return k.publicKey == e.about.publicKey;
                        }))
        {
            continue;
        }

        if (!store(e.key, why))
        {
            return std::nullopt;
        }

        SavedKey k = e.about;

        const bool taken = std::any_of(keys.begin(), keys.end(),
                                       [&](const SavedKey& o)
                                       {
                                           return o.state == k.state;
                                       });
        if (k.state != State::Retired && taken)
        {
            k.state = State::Retired;
        }

        index->keys.push_back(k);
        m_failed.erase(k.publicKey);
        ++added;
    }

    return writeIndex(*index, why) ? std::optional(added) : std::nullopt;
}

bool KeyRing::remove(const std::string& publicKey, std::string* why)
{
    const std::lock_guard lock(m_mutex);
    auto index = readIndex(why);

    if (!index)
    {
        return false;
    }

    std::vector<SavedKey>& keys = index->keys;
    if (std::erase_if(keys,
                      [&](const SavedKey& k)
                      {
                          return k.publicKey == publicKey;
                      }) == 0)
    {
        *why = "That key is not saved here.";
        return false;
    }

    if (!m_store->remove(entry(publicKey)))
    {
        *why = "The key could not be removed from " + m_store->describe() + ".";
        return false;
    } // still listed, so it can be tried again

    if (!writeIndex(*index, why))
    {
        return false;
    }

    if (const auto it = m_loaded.find(publicKey); it != m_loaded.end())
    {
        base::Secret::wipe(it->second);
        m_loaded.erase(it);
    }

    m_failed.erase(publicKey);
    return true;
}

// ---- the GitHub token -------------------------------------------------------------------------------------------------

std::vector<std::string> KeyRing::githubApis() const
{
    const std::lock_guard lock(m_mutex);
    return readIndex(nullptr).value_or(Index()).github;
}

bool KeyRing::hasGithubToken(const std::string& api) const
{
    const auto apis = githubApis();
    return std::find(apis.begin(), apis.end(), api) != apis.end();
}

std::string KeyRing::githubToken(const std::string& api)
{
    const std::lock_guard lock(m_mutex);

    if (const auto it = m_tokens.find(api); it != m_tokens.end())
    {
        return it->second;
    }

    if (!hasGithubToken(api))
    {
        return {};
    }

    const auto answer = m_store->read(githubEntry(api));
    return answer.secret ? m_tokens[api] = *answer.secret : std::string();
}

// It goes into a header line.
bool KeyRing::isToken(const std::string& token)
{
    return !token.empty() && std::all_of(token.begin(), token.end(),
                                         [](unsigned char c)
                                         {
                                             return c > 0x20 && c < 0x7f;
                                         });
}

bool KeyRing::saveGithubToken(const std::string& api, const std::string& token, std::string* why)
{
    const std::lock_guard lock(m_mutex);

    if (!isToken(token))
    {
        *why = "That isn't a token.";
        return false;
    }

    auto index = readIndex(why);

    if (!index)
    {
        return false;
    }

    if (!m_store->keep(githubEntry(api), token, "Updraft GitHub token"))
    {
        *why = "The token could not be saved in " + m_store->describe() + ".";
        return false;
    }

    if (std::find(index->github.begin(), index->github.end(), api) == index->github.end())
    {
        index->github.push_back(api);
    }

    if (!writeIndex(*index, why))
    {
        return false;
    }

    m_tokens[api] = token;
    return true;
}

bool KeyRing::removeGithubToken(const std::string& api, std::string* why)
{
    const std::lock_guard lock(m_mutex);
    auto index = readIndex(why);

    if (!index)
    {
        return false;
    }

    if (!m_store->remove(githubEntry(api)))
    {
        *why = "The token could not be removed from " + m_store->describe() + ".";
        return false;
    }

    std::erase(index->github, api);
    m_tokens.erase(api);
    return writeIndex(*index, why);
}

bool KeyRing::holds(const std::string& fingerprint) const
{
    const auto keys = all();
    return std::any_of(keys.begin(), keys.end(),
                       [&](const SavedKey& k)
                       {
                           return k.state != State::Retired && KeyFingerprint::of(k.publicKey) == fingerprint;
                       });
}

// ---- the root ----------------------------------------------------------------------------------------------------------

bool KeyRing::hasRootKey(const std::string& publicKey) const
{
    const std::lock_guard lock(m_mutex);
    const auto root = savedRoot();
    return root && root->publicKey == publicKey && (!root->copied || root->left.count() > 0);
}

std::optional<base::TimePoint> KeyRing::rootSince(const Index& index) const
{
    const auto saved = base::Time::parseIso(index.rootSaved);
    return saved && *saved <= m_clock() + std::chrono::hours(24) ? saved : std::nullopt;
}

// Without a date that makes sense nobody knows how long it has been here, nor whether the rest is right: it counts as the only copy.
std::optional<KeyRing::SavedRoot> KeyRing::rootOf(const Index& index) const
{
    if (index.root.empty())
    {
        return std::nullopt;
    }

    const auto saved = rootSince(index);

    if (!saved)
    {
        return SavedRoot
        {
            index.root,
            false,
            {}
        };
    }

    return SavedRoot
    {
        index.root,
        index.rootCopied,
        std::max(std::chrono::seconds(0),
                 std::chrono::ceil<std::chrono::seconds>(*saved + kRootStays - m_clock()))
    };
}

std::optional<KeyRing::SavedRoot> KeyRing::savedRoot() const
{
    const std::lock_guard lock(m_mutex);
    return rootOf(readIndex(nullptr).value_or(Index()));
}

// Read each time and not kept in memory: it is needed four times a year.
KeyRing::Loaded KeyRing::rootKey(const std::string& publicKey)
{
    const std::lock_guard lock(m_mutex);

    if (!hasRootKey(publicKey))
    {
        return { {}, "The root's key is not saved on this computer." };
    }

    auto answer = m_store->read(rootEntry(publicKey));

    if (!answer.secret)
    {
        return { {}, "The root's key was not given out by " + m_store->describe() + ".", answer.refused };
    }

    auto key = ApprovalKey::parse(*answer.secret);
    base::Secret::wipe(*answer.secret);

    if (!key.ok() || ApprovalKey::publicKeyOf(key.key) != publicKey)
    {
        return { {}, "The saved root key is damaged." };
    }

    return { key.key, {} };
}

bool KeyRing::saveRootKey(const std::string& key, bool copied, std::string* why)
{
    const std::lock_guard lock(m_mutex);
    const std::string pub = ApprovalKey::publicKeyOf(key);

    if (pub.empty())
    {
        *why = "That isn't an Ed25519 secret key.";
        return false;
    }

    auto index = readIndex(why);

    if (!index)
    {
        return false;
    }

    if (!index->root.empty() && index->root != pub && !removeRootKey(why))
    {
        return false;
    }

    if (!m_store->keep(rootEntry(pub), Crypto::toBase64(key), "Updraft root key"))
    {
        *why = "The key could not be saved in " + m_store->describe() + ".";
        return false;
    }

    index->rootCopied = copied || (index->root == pub && index->rootCopied);
    index->root = pub;
    index->rootSaved = base::Time::toIso(m_clock());
    return writeIndex(*index, why);
}

std::string KeyRing::copyRootTo(const std::string& file)
{
    const std::lock_guard lock(m_mutex);
    std::string why;
    auto index = readIndex(&why);

    if (!index)
    {
        return why;
    }

    if (index->root.empty())
    {
        return "The root's key is not saved on this computer.";
    }

    auto key = rootKey(index->root);

    if (!key.ok())
    {
        return key.error;
    }

    std::string text = Crypto::toBase64(key.key) + "\n";
    const bool written = Fs::writeFileAtomic(file, text, Fs::Access::Private, &why);
    base::Secret::wipe(text);
    base::Secret::wipe(key.key);

    if (!written)
    {
        return why;
    }

    auto back = ApprovalKey::load(KeyRef::file(file));
    const bool same = back.ok() && ApprovalKey::publicKeyOf(back.key) == index->root;
    base::Secret::wipe(back.key);

    if (!same)
    {
        return "The copy can't be read back: " + (back.ok() ? "it holds another key." : back.error);
    }

    if (rootOf(*index)->left.count() == 0)
    {
        index->rootSaved = base::Time::toIso(m_clock()); // not gone the moment its first copy is written
    }

    index->rootCopied = true;
    return writeIndex(*index, &why) ? std::string() : why;
}

bool KeyRing::forgetOldRoot(std::string* why)
{
    const std::lock_guard lock(m_mutex);
    const auto root = savedRoot();
    return !root || !root->copied || root->left.count() > 0 || removeRootKey(why);
}

bool KeyRing::removeRootKey(std::string* why, bool theOnlyCopy)
{
    const std::lock_guard lock(m_mutex);
    auto index = readIndex(why);

    if (!index || index->root.empty())
    {
        return bool(index);
    }

    if (!theOnlyCopy && !rootOf(*index)->copied)
    {
        *why = "This may be the only copy of the root key. Save another first, on the Overview page.";
        return false;
    }

    if (!m_store->remove(rootEntry(index->root)))
    {
        *why = "The key could not be removed from " + m_store->describe() + ".";
        return false;
    }

    index->root.clear();
    index->rootSaved.clear();
    index->rootCopied = false;
    return writeIndex(*index, why);
}

} // namespace updraft::keys
