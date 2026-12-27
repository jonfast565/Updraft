// +--------------------------------------------------------------------------------------------------+
// | File:        KeyRing.h                                                                           |
// | Description: The approval keys kept on this computer.                                            |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/base/Json.h"
#include "updraft/base/Time.h"
#include "updraft/keys/Export.h"
#include "updraft/keys/SavedKey.h"
#include "updraft/keys/State.h"
#include "updraft/secret_store/SecretStore.h"

#include <chrono>
#include <functional>
#include <map>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <vector>

namespace updraft::keys
{

// The approval keys kept on this computer. The secrets are in the system's secret store; which there are, and what for,
// is in a file, so asking "is one saved?" never brings up the system's own prompt. A secret is read when first needed
// and then held in memory until the program ends. Safe to use from several threads, and from several programs one after
// the other.
class UPDRAFT_KEYS_EXPORT KeyRing
{
public:
    // `file` holds what is public; "" keeps that in memory too.
    KeyRing(std::shared_ptr<secret_store::SecretStore> store, std::string file);
    ~KeyRing();
    KeyRing(const KeyRing&) = delete;
    KeyRing& operator=(const KeyRing&) = delete;

    static KeyRing& shared(); // in memory, until useSystem()
    static void useSystem();  // once, in main(): the user's own keys
    static void use(std::unique_ptr<KeyRing> ring);
    static std::string systemFile();

    bool lasting() const { return m_store->persistent(); } // false: saving here would be for this run only

    std::string where() const { return m_store->describe(); }

    std::vector<SavedKey> all(std::string* problem = nullptr) const; // problem: the file is damaged
    std::optional<SavedKey> approver() const;                        // the active one

    struct Loaded
    {
        // 64 raw bytes, or why not in one sentence
        std::string key;
        std::string error;
        bool refused = false; // the store would not hand it out

        bool ok() const { return !key.empty(); }
    };

    Loaded approvalKey();        // one that could not be had is not asked for again before askAgain()
    std::string problem() const; // why the last signingKey() gave none; "" when it did, or was not asked
    std::vector<std::string> openingKeys(
        std::string* problem = nullptr); // every saved key, the retired ones too: for reading, never for approving
    void askAgain();                     // after a refusal, when the user tries once more

    // Saves `key` as the one that approves. The one it takes the place of is retired.
    bool add(const std::string& key, std::string* why);
    bool remove(const std::string& publicKey, std::string* why);
    // The second slot, while a key waits for its certificate: saved, but approver() goes on giving the one before. One
    // at a time.
    bool addNext(const std::string& key, std::string* why);
    std::optional<SavedKey> next() const;
    bool activateNext(std::string* why);           // it approves from now on, and the one before is retired
    Loaded secretOf(const std::string& publicKey); // of any saved key, whatever its state

    struct Entry
    {
        SavedKey about;
        std::string key;
    };

    // Takes keys back from a backup. What is here already stays as it is, and a key in use stays in use: how many were
    // new.
    std::optional<int> restore(const std::vector<Entry>& entries, std::string* why);

    // The GitHub token used to publish, one for each API address; "" when none is saved. It approves nothing.
    bool hasGithubToken(const std::string& api) const; // without asking the system for it
    std::string githubToken(const std::string& api);
    static bool isToken(const std::string& token); // whether it can be one at all
    bool saveGithubToken(const std::string& api, const std::string& token, std::string* why);
    bool removeGithubToken(const std::string& api, std::string* why);
    std::vector<std::string> githubApis() const;

    // Whether the key with that fingerprint is one this computer approves with or waits to: its owner sits here.
    bool holds(const std::string& fingerprint) const;

    // The fleet's root key, for whoever chose to keep it here rather than offline. By the root's public key; one at a
    // time. It is never among the keys above: it approves trust files only. It stays 30 days, and the only copy there
    // is stays until there is another: a fleet without its root key can't be changed any more.
    static constexpr std::chrono::hours kRootStays{ 30 * 24 };

    struct SavedRoot
    {
        std::string publicKey;
        bool copied = false;
        std::chrono::seconds left{};
    }; // left: 0 when its time is up, or not known

    std::optional<SavedRoot> savedRoot() const; // whichever root's it is, also one that is no longer handed out
    bool hasRootKey(const std::string& publicKey) const; // without asking the system for it
    Loaded rootKey(const std::string& publicKey);
    bool saveRootKey(const std::string& key, bool copied,
                     std::string* why);              // copied: there is another, such as the file it came from
    std::string copyRootTo(const std::string& file); // and reads it back; "" or why not
    bool removeRootKey(std::string* why, bool theOnlyCopy = false); // the only copy goes only when that is said
    bool forgetOldRoot(std::string* why);                           // once its time is up. False: the store kept it

    void setClock(std::function<base::TimePoint()> clock) { m_clock = std::move(clock); }

    static const char* name(State state);

private:
    struct Index
    {
        std::vector<SavedKey> keys;
        std::vector<std::string> github;
        std::string root;
        std::string rootSaved;
        bool rootCopied = false;
    };

    static std::unique_ptr<KeyRing>& current();

    std::optional<Index> readIndex(std::string* why) const;
    static std::optional<Index> parseIndex(const std::string& text, std::string* reason);
    static std::optional<SavedKey> parseKey(const base::Json& entry);
    bool writeIndex(const Index& index, std::string* why);
    Loaded load(const SavedKey& k);
    bool store(const std::string& key, std::string* why);
    std::optional<base::TimePoint> rootSince(const Index& index) const; // none: missing, damaged or in the future
    std::optional<SavedRoot> rootOf(const Index& index) const;
    static std::string entry(const std::string& publicKey);

    static std::string rootEntry(const std::string& publicKey) { return "root " + entry(publicKey); }

    static std::string githubEntry(const std::string& api) { return "github token " + api; }

    mutable std::recursive_mutex m_mutex;
    std::shared_ptr<secret_store::SecretStore> m_store;
    std::function<base::TimePoint()> m_clock = base::Time::now;
    // m_text: the index when there is no file
    std::string m_file;
    std::string m_text;
    std::map<std::string, std::string> m_loaded; // by public key
    std::map<std::string, Loaded> m_failed;
    std::map<std::string, std::string> m_tokens; // by API address
};

} // namespace updraft::keys
