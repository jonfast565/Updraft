#pragma once
#include "updraft/base/Json.h"
#include "updraft/model/Export.h"

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace updraft {

// How one signing key was followed by the next. A chain starts at a root key; each step adds a key or retires one, and at most
// two are valid at a time. Keys are 32 raw bytes here, base64 in files.
//
// A step is a payload and signatures over its bytes. The payload names the root, its number and the hash of the step before, so no
// step can be moved, left out or put into another chain:
//   {"type":"updraft-key-step","format":1,"root":"<base64>","sequence":1,"previous":"<sha256>","action":"add"|"retire",
//    "key":"<base64>","manifests":["<sha256>", ...]}
// "add" is signed by a valid key and by the new one, which proves that its secret is held and lets a machine that knows only the new
// key trust the chain. "retire" is signed by the other valid key, whichever that is: a key whose secret was lost can be taken out
// too. It lists the release manifests of the retired key that stay good.
class UPDRAFT_MODEL_EXPORT KeyChain {
public:
    static constexpr const char *kType = "updraft-key-step";
    static constexpr std::size_t kMaxSteps = 512, kMaxManifests = 8000, kMaxValid = 2;
    enum class Action { Add, Retire };
    struct Signature { std::string key, signature; };                         // raw bytes
    struct Step { std::string payload; std::vector<Signature> signatures; };

    explicit KeyChain(std::string root) : m_root(std::move(root)), m_known{m_root}, m_valid{m_root}, m_last(hashOfRoot(m_root)) {}

    // Every step is checked again from the root on; nullopt and the reason when any is wrong.
    static std::optional<KeyChain> read(const base::Json &o, std::string *why);
    base::Json toJson() const;
    std::string append(Step s);                                               // "" or why it does not follow
    std::string payload(Action a, std::string_view key, const std::vector<std::string> &manifests = {}) const;   // of the next step

    const std::string &root() const { return m_root; }
    std::int64_t sequence() const { return std::int64_t(m_steps.size()); }
    const std::vector<std::string> &known() const { return m_known; }         // every key there ever was, oldest first
    const std::vector<std::string> &valid() const { return m_valid; }         // one or two, the older first
    bool knows(std::string_view key) const;
    bool isValid(std::string_view key) const;
    // A release manifest signed by a retired key before it was retired.
    bool keeps(std::string_view retiredKey, std::string_view manifestSha256) const;
    // Whether this is `older` with nothing or more steps after it.
    bool continues(const KeyChain &older) const;

private:
    struct Retired { std::string key; std::vector<std::string> manifests; };
    std::string add(const std::string &key, const Step &s);
    std::string retire(const std::string &key, const base::Json &manifests, const Step &s);
    static bool signedBy(const Step &s, std::string_view key);
    static std::string hashOfRoot(const std::string &root);

    std::string m_root;
    std::vector<std::string> m_known, m_valid;
    std::vector<Retired> m_retired;
    std::vector<Step> m_steps;
    std::string m_last;                                                       // hash the next step has to name
};

// keys.json: {"format":1,"chains":[{"root":"<base64>","steps":[{"payload":"<base64>","signatures":[{"key":..,"signature":..}]}]}]}.
// It needs no signature of its own: a machine follows a chain only from a key it already trusts.
class UPDRAFT_MODEL_EXPORT KeyFile {
public:
    static constexpr const char *kName = "keys.json";
    static constexpr std::size_t kMaxBytes = 1024 * 1024, kMaxChains = 65;   // the publisher's and command_keys'
    static std::optional<KeyFile> parse(std::string_view text, std::string *why);
    std::string dump() const;
    const KeyChain *find(std::string_view key) const;                         // the chain with that key anywhere in it
    std::string put(KeyChain chain);                                          // replaces the one with its root; "" or why not
    const std::vector<KeyChain> &chains() const { return m_chains; }
    static std::string beside(const std::string &policyPath);                 // "a/channels.json" -> "a/keys.json"

private:
    std::vector<KeyChain> m_chains;
};

} // namespace updraft
