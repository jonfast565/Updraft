#pragma once
#include "updraft/keys/Export.h"
#include "updraft/secret_store/SecretStore.h"

#include <map>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace updraft::keys {

enum class Role { Commands, Releases };    // what a key signs: commands to machines; policies, manifests and packages
enum class State { Active, Retired, Next };   // retired: signs nothing any more, but still opens what was sealed to it; next: signs nothing yet

// What is known of a saved key without asking the system for its secret.
struct UPDRAFT_KEYS_EXPORT SavedKey {
    std::string publicKey;   // 32 raw bytes
    Role role = Role::Commands;
    State state = State::Active;
    std::string added;       // RFC 3339, UTC
};

// The signing keys kept on this computer. The secrets are in the system's secret store; which there are, and what for, is
// in a file, so asking "is one saved?" never brings up the system's own prompt. A secret is read when first needed and then
// held in memory until the program ends. Safe to use from several threads, and from several programs one after the other.
class UPDRAFT_KEYS_EXPORT KeyRing {
public:
    // `file` holds what is public; "" keeps that in memory too.
    KeyRing(std::shared_ptr<secret_store::SecretStore> store, std::string file);
    ~KeyRing();
    KeyRing(const KeyRing &) = delete;
    KeyRing &operator=(const KeyRing &) = delete;

    static KeyRing &shared();         // in memory, until useSystem()
    static void useSystem();          // once, in main(): the user's own keys
    static void use(std::unique_ptr<KeyRing> ring);
    static std::string systemFile();

    bool lasting() const { return m_store->persistent(); }   // false: saving here would be for this run only
    std::string where() const { return m_store->describe(); }

    std::vector<SavedKey> all(std::string *problem = nullptr) const;   // problem: the file is damaged
    std::optional<SavedKey> signer(Role role) const;   // the active one; for releases the commands key when there is no other

    struct Loaded {
        std::string key, error;   // 64 raw bytes, or why not in one sentence
        bool refused = false;     // the store would not hand it out
        bool ok() const { return !key.empty(); }
    };
    Loaded signingKey(Role role);   // one that could not be had is not asked for again before askAgain()
    std::string problem(Role role) const;   // why the last signingKey() gave none; "" when it did, or was not asked
    std::vector<std::string> openingKeys(std::string *problem = nullptr);   // every saved key, the retired ones too: for reading, never for signing
    void askAgain();                                          // after a refusal, when the user tries once more

    // Saves `key` for `role`. The one it takes the place of is retired.
    bool add(const std::string &key, Role role, std::string *why);
    bool remove(const std::string &publicKey, std::string *why);   // for every role
    // The second slot, while machines get to know a key: saved, but signer() goes on giving the one before. One at a time.
    bool addNext(const std::string &key, Role role, std::string *why);
    std::optional<SavedKey> next() const;
    bool activateNext(std::string *why);                      // it signs from now on, and the one before is retired
    Loaded secretOf(const std::string &publicKey);            // of any saved key, whatever its state

    struct Entry { SavedKey about; std::string key; };
    // Takes keys back from a backup. What is here already stays as it is, and a key in use stays in use: how many were new.
    std::optional<int> restore(const std::vector<Entry> &entries, std::string *why);

    // The GitHub token used to publish, one for each API address; "" when none is saved. It signs nothing.
    bool hasGithubToken(const std::string &api) const;           // without asking the system for it
    std::string githubToken(const std::string &api);
    static bool isToken(const std::string &token);              // whether it can be one at all
    bool saveGithubToken(const std::string &api, const std::string &token, std::string *why);
    bool removeGithubToken(const std::string &api, std::string *why);
    std::vector<std::string> githubApis() const;

    static const char *name(Role role);
    static const char *name(State state);
    static std::optional<Role> role(std::string_view name);

private:
    struct Index { std::vector<SavedKey> keys; std::vector<std::string> github; };
    std::optional<Index> readIndex(std::string *why) const;
    bool writeIndex(const Index &index, std::string *why);
    Loaded load(const SavedKey &k);
    bool store(const std::string &key, std::string *why);
    static std::string entry(const std::string &publicKey);
    static std::string githubEntry(const std::string &api) { return "github token " + api; }

    mutable std::recursive_mutex m_mutex;
    std::shared_ptr<secret_store::SecretStore> m_store;
    std::string m_file, m_text;   // m_text: the index when there is no file
    std::map<std::string, std::string> m_loaded;   // by public key
    std::map<std::string, Loaded> m_failed;
    std::map<std::string, std::string> m_tokens;   // by API address
};

} // namespace updraft::keys
