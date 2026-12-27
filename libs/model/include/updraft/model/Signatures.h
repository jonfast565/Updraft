// +--------------------------------------------------------------------------------------------------+
// | File:        Signatures.h                                                                        |
// | Description: The signatures of one document:                                                     |
// |              {"format":1,"signatures":[{"key":"<fingerprint>","signature":"<base64>"}]} in a     |
// |              .sig file; a command carries the same list in its envelope.                         |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/base/Json.h"
#include "updraft/model/DocumentKind.h"
#include "updraft/model/Export.h"
#include "updraft/model/Signature.h"

#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace updraft
{

// The signatures of one document: {"format":1,"signatures":[{"key":"<fingerprint>","signature":"<base64>"}]} in a .sig
// file; a command carries the same list in its envelope.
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
