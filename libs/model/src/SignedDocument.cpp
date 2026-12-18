#include "updraft/model/SignedDocument.h"

#include "updraft/base/Crypto.h"

namespace updraft {

using base::Crypto;

std::string SignedDocument::verify(std::string_view document, std::string_view signatureFile, std::string_view publicKeyBase64)
{
    const auto key = Crypto::fromBase64(publicKeyBase64, Crypto::kPublicKeyBytes);
    if (!key) return "invalid public key";
    const auto sig = Crypto::fromBase64(signatureFile, Crypto::kSignatureBytes);
    if (!sig) return "malformed signature file";
    if (!Crypto::verify(document, *sig, *key)) return "signature verification failed";
    return {};
}

std::string SignedDocument::sign(std::string_view document, std::string_view secretKey)
{
    const std::string sig = Crypto::sign(document, secretKey);
    return sig.empty() ? std::string() : Crypto::toBase64(sig) + '\n';
}

} // namespace updraft
