#pragma once
#include "updraft/model/Export.h"
#include "updraft/model/KeyChain.h"

#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace updraft {

// The keys a machine trusts today: those its owner configured, and what they were followed by (KeyChain). The owner's file is never
// changed; what was learned is kept in the machine's state. Used by the agent and by the small clients.
class UPDRAFT_MODEL_EXPORT TrustedKeys {
public:
    TrustedKeys() = default;
    // `publisher`: public_key as configured (base64); `others`: raw keys of command_keys; `saved`: toJson() of last time, "" = none.
    // A record that can't be read trusts nothing, rather than a key that may have been retired: see problem().
    TrustedKeys(std::string publisher, std::vector<std::string> others, std::string_view saved);

    const std::string &problem() const { return m_problem; }
    // What machine ids are made from (base64, as it was configured). It stays when the publisher's key is followed by another.
    const std::string &idKey() const { return m_idKey; }

    enum class Adopted { Same, Changed, Refused };
    // Takes over what a keys.json says about the keys trusted here. Only a longer continuation of what is known counts: an older file
    // changes nothing. A chain that tells another story is refused, and what is known of it stays; the others are not held up by it, or
    // one operator's stolen key could keep the publisher's from moving on. `why` is then set even when the answer is Changed.
    Adopted adopt(std::string_view keysJson, std::string *why);
    std::string toJson() const;       // what to keep; "" while there is nothing to

    std::vector<std::string> publisher() const { return keysFor(m_publisher); }   // raw, valid today, the older first; none after a problem
    // What stands for a configured key today: itself while no chain has it.
    std::vector<std::string> keysFor(std::string_view configured) const;
    const KeyChain *chainOf(std::string_view key) const { return m_chains.find(key); }
    // The highest number of steps over all chains, so that two machines can be compared.
    std::int64_t sequence() const;
    // Whether the publisher's key as configured is no longer enough: a program that knows nothing of chains would be cut off.
    bool movedOn() const;

    // "" when a valid publisher key signed `document`. `signature`: the text of the .sig file.
    std::string verify(std::string_view document, std::string_view signature) const;
    // The same for a release manifest, for which a retired key counts too when it was signed before that.
    std::string verifyManifest(std::string_view document, std::string_view signature) const;

private:
    bool read(std::string_view saved);
    bool concerns(const KeyChain &c) const;

    std::string m_publisher, m_publisherText, m_idKey, m_problem;
    std::vector<std::string> m_others;
    KeyFile m_chains;
};

} // namespace updraft
