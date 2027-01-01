// +--------------------------------------------------------------------------------------------------+
// | File:        EnrollCode.h                                                                        |
// | Description: What a new machine is given once, to become part of the fleet.                      |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2027-01-01                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/base/Crypto.h"
#include "updraft/base/Json.h"
#include "updraft/model/Export.h"
#include "updraft/model/VouchedServer.h"

#include <optional>
#include <string>
#include <string_view>

namespace updraft
{

// What a new machine is given once, to become part of the fleet. It has two halves: the open one goes to the fleet
// server, which knows only its hash. The secret one never leaves the machine and the console that made the code. With
// it the machine makes a check value over its new key, so a server that puts a key of its own in a machine's place is
// found out.
//
// The secret half is worked out from the personal key of whoever made the code and the open half's hash. So it is kept
// nowhere, and every console with that person's key can check the machines.
class UPDRAFT_MODEL_EXPORT EnrollCode
{
public:
    static constexpr std::size_t kHalf = 16;

    // `open`: kHalf random bytes, made by the caller. nullopt for a wrong size or a key that is not whole.
    static std::optional<EnrollCode> from(std::string open, std::string_view makersKey);
    // Either case, spaces and dashes don't matter; a slip in typing is noticed.
    static std::optional<EnrollCode> parse(std::string_view text, std::string* why);
    std::string text() const; // "ABCDE-FGHIJ-...", a secret as a whole

    const std::string& open() const { return m_open; }

    const std::string& secret() const { return m_secret; }

    std::string hash() const { return hashOf(m_open); } // what the server keeps

    static std::string hashOf(std::string_view open);                                // lower-case hex
    static std::string secretFor(std::string_view hash, std::string_view makersKey); // "" when that key is not whole

    // Over the machine's id and its new public key; lower-case hex.
    static std::string check(std::string_view secret, std::string_view machine, std::string_view publicKey);
    static bool checks(std::string_view value, std::string_view secret, std::string_view machine,
                       std::string_view publicKey);

    // Over the fleet's root certificate (DER), made with the code: with it a machine that knows no root yet can tell
    // the right one from any that the server would like it to have. Lower-case hex.
    static std::string rootCheck(std::string_view secret, std::string_view root);
    bool vouchesFor(std::string_view root, std::string_view check) const;

    // The same over the fleet's server: a machine with the code believes it before a trust file lists it
    // (Trust::vouchFor).
    static std::string serverCheck(std::string_view secret, const VouchedServer& server);
    bool vouchesFor(const VouchedServer& server, std::string_view check) const;

    // What a machine with this code sends to /v1/enroll for its new key.
    base::Json request(const std::string& machine, std::string_view newSecret) const;

    // For systems without a random source fit for keys: the machine's key, worked out from the secret half. The code
    // must be for one machine.
    base::Crypto::KeyPair keyFor(std::string_view machine) const;

private:
    static std::string labelled(std::string_view what, std::string_view data);
    static std::string sum(const std::string& halves);
    static std::string about(std::string_view machine, std::string_view publicKey);

    EnrollCode(std::string open, std::string secret)
        : m_open(std::move(open)),
          m_secret(std::move(secret))
    {}

    std::string m_open;
    std::string m_secret;
};

} // namespace updraft
