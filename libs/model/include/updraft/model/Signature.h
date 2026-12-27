// +--------------------------------------------------------------------------------------------------+
// | File:        Signature.h                                                                         |
// | Description: An Ed25519 signature over a document of one kind, with the fingerprint of the key   |
// |              it names.                                                                           |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/model/DocumentKind.h"
#include "updraft/model/Export.h"

#include <optional>
#include <string>
#include <string_view>

namespace updraft
{

struct UPDRAFT_MODEL_EXPORT Signature
{
    std::string key;       // KeyFingerprint of the key it names; a hint for looking the key up, proven by verifying
    std::string signature; // 64 raw bytes

    static std::string kindName(DocumentKind kind);
    // Over "updraft-<kind>-v1\n" and the raw bytes of the document. nullopt when `secretKey` is not a whole Ed25519
    // key.
    static std::optional<Signature> make(DocumentKind kind, std::string_view document, std::string_view secretKey);
    bool verify(DocumentKind kind, std::string_view document, std::string_view publicKey) const;

    static std::string signedBytes(DocumentKind kind, std::string_view document);
};

} // namespace updraft
