#pragma once
#include "updraft/base/Json.h"
#include "updraft/fleet/Command.h"
#include "updraft/fleet/Export.h"

#include <functional>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace updraft::fleet {

// A public key's name everywhere outside the key list itself: the SHA-256 of its 32 raw bytes, in lower-case hex. Keys
// are always compared by the whole of it; the short form is only for people to read.
class UPDRAFT_FLEET_EXPORT KeyFingerprint {
public:
    static constexpr std::size_t kLength = 64;
    static std::string of(std::string_view rawPublicKey);
    static bool valid(std::string_view fingerprint);
    static std::string shortForm(std::string_view fingerprint);   // the first 16 digits
};

// One key that signed something, and what the owner of the list calls its holder ("" when they gave no label).
struct UPDRAFT_FLEET_EXPORT Signer {
    std::string fingerprint;
    std::string label;
    std::string name() const;   // the label, or "key 0123456789abcdef"
    friend bool operator==(const Signer &a, const Signer &b) { return a.fingerprint == b.fingerprint && a.label == b.label; }
};

// Who signed a command, established by the verifier from the signatures and the key list on this machine: never from
// anything typed into the command or said by the server.
struct UPDRAFT_FLEET_EXPORT SignedBy {
    bool listed = false;           // the machine has a command_keys list; false = the single publisher key
    std::vector<Signer> signers;   // in the order of the list: the order in the envelope is the relay's to choose

    // Words for the person at the screen: "Alex from IT", "Alex from IT and Sam", "key 0123456789abcdef", or (single
    // publisher key: nobody in particular is known) "an administrator of this fleet".
    std::string describe() const;
};

// The label of a key: one line a person can trust the look of.
class UPDRAFT_FLEET_EXPORT SignerLabel {
public:
    static constexpr std::size_t kMaxLength = 60;   // UTF-16 units
    static bool valid(std::string_view label);
    // Two labels with the same folded form look alike: case, composition and the width or number of spaces are ignored.
    static std::string folded(std::string_view label);
    // Text from elsewhere made safe to read before signing: control, bidirectional and invisible characters become
    // "<U+202E>". Line breaks and tabs stay.
    static std::string revealed(std::string_view text);

private:
    static bool misleading(char32_t c);
};

struct UPDRAFT_FLEET_EXPORT CommandKey {
    std::string publicKey;                // 32 raw bytes
    std::string label;
    std::vector<CommandAction> actions;   // what it may sign
    std::string holder = {};              // the same for keys that followed one another: together they are one signer. "" = the key itself
    const std::string &who() const { return holder.empty() ? publicKey : holder; }
    std::string fingerprint() const { return KeyFingerprint::of(publicKey); }
    std::string signerName() const { return Signer{fingerprint(), label}.name(); }
    bool allows(CommandAction a) const;
};

// The operators' keys and the actions that need two of them. The machine owner's config holds it (command_keys and
// require_cosign); an operator keeps the same two lists in a file so the console and CLI can put names to signatures.
//
//   "command_keys":   [{"key": "<base64 Ed25519 public key>", "label": "Alex from IT", "actions": ["install", "run-script"]}, ...]
//   "require_cosign": ["run-script", ...]
class UPDRAFT_FLEET_EXPORT CommandKeys {
public:
    static constexpr std::size_t kMaxKeys = 64;

    // Both members of `config`, checked as a whole; nullopt (and *why) when anything in them is wrong or could never
    // work. With neither present the result is empty: the single publisher key.
    static std::optional<CommandKeys> read(const base::Json &config, std::string *why);
    base::Json toJson() const;   // what read() takes; public keys and labels only
    static std::optional<CommandKeys> load(const std::string &file, std::string *why);   // the same from a JSON file

    // What became of a key: the first one of its line, every key of the line in order, and those valid today.
    struct Line { std::string first; std::vector<std::string> known, valid; };
    // The list as it stands after keys were followed by others. A key that is no longer valid is out; one that followed a listed key
    // has exactly its rights and label.
    CommandKeys followed(const std::function<std::optional<Line>(const std::string &key)> &lineOf) const;
    // One key for each holder, where possible the one that signed: a list read() takes, for checking one command again.
    CommandKeys onePerHolder(const std::vector<Signer> &signers) const;

    bool empty() const { return m_keys.empty(); }
    const std::vector<CommandKey> &keys() const { return m_keys; }
    const std::vector<CommandAction> &cosigned() const { return m_cosign; }
    const CommandKey *find(std::string_view fingerprint) const;
    bool needsCosign(CommandAction a) const;
    // Why machines with this list would refuse `action` signed by that key, alone or (cosign) as the first of two; "" =
    // they would not. A console's own list may be out of date: this is advice, the agent decides.
    std::string signingProblem(CommandAction action, std::string_view fingerprint, bool cosign) const;
    Signer signer(std::string_view fingerprint) const;   // with the list's label, "" when it has none or is not listed

private:
    bool readKeys(const base::Json &list, std::string *why);
    bool readKey(const base::Json &entry, std::string *why);
    bool readCosign(const base::Json &list, std::string *why);
    static bool readActions(const base::Json &list, const std::string &what, std::vector<CommandAction> *out, std::string *why);

    std::vector<CommandKey> m_keys;
    std::vector<CommandAction> m_cosign;
};

} // namespace updraft::fleet
