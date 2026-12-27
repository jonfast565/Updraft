#pragma once
#include "updraft/base/Json.h"
#include "updraft/model/Export.h"

#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace updraft
{

// A public key's name everywhere outside the trust file itself: the SHA-256 of its 32 raw bytes, in lower-case hex. Keys are always
// compared by the whole of it; the short form is only for people to read.
class UPDRAFT_MODEL_EXPORT KeyFingerprint
{
public:
    static constexpr std::size_t kLength = 64;
    static std::string of(std::string_view rawPublicKey);
    static bool valid(std::string_view fingerprint);
    static std::string shortForm(std::string_view fingerprint); // the first 16 digits
};

// What a signed document is. It is part of what is signed, so one kind can never be offered as another.
enum class DocumentKind
{
    Trust,
    Root,
    Policy,
    Release,
    Command,
    Request,
    Machine,
    Proof,
    Vouch,
    Settings,
    Session,
    Output,
    Nearby,
    Package,
    Activation,
    Catalog,
    Grant,
    StepBack
};

struct UPDRAFT_MODEL_EXPORT Signature
{
    std::string key;       // KeyFingerprint of the key it names; a hint for looking the key up, proven by verifying
    std::string signature; // 64 raw bytes

    static std::string kindName(DocumentKind kind);
    // Over "updraft-<kind>-v1\n" and the raw bytes of the document. nullopt when `secretKey` is not a whole Ed25519 key.
    static std::optional<Signature> make(DocumentKind kind, std::string_view document, std::string_view secretKey);
    bool verify(DocumentKind kind, std::string_view document, std::string_view publicKey) const;
};

// The signatures of one document: {"format":1,"signatures":[{"key":"<fingerprint>","signature":"<base64>"}]} in a .sig file; a command
// carries the same list in its envelope.
class UPDRAFT_MODEL_EXPORT Signatures
{
public:
    static constexpr std::size_t kMax = 4;
    static constexpr std::size_t kMaxBytes = 4096;

    static std::optional<Signatures> parse(std::string_view sigFile, std::string* why);
    std::string dump() const;
    // The list alone, as a command's envelope has it.
    static std::optional<Signatures> read(const base::Json& list, std::string* why);
    base::Json toJson() const;
    // Publisher side: the .sig file of one signer; "" when `secretKey` is not a whole Ed25519 key.
    static std::string file(DocumentKind kind, std::string_view document, std::string_view secretKey);

    std::vector<Signature> list; // one to kMax, each naming another key
};

} // namespace updraft
