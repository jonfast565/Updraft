#include "updraft/package/PackageSignature.h"

#include "updraft/base/Crypto.h"
#include "updraft/base/Json.h"
#include "updraft/base/Text.h"

namespace updraft::pkg {

using base::Crypto;
using base::Json;

namespace {
constexpr auto kType = "updraft-package";
}

std::string PackageSignature::sign(std::string_view sha256Hex, std::int64_t size, std::string_view secretKey)
{
    Json statement;
    statement.set("type", kType).set("sha256", base::Text::lower(sha256Hex)).set("size", size);
    const std::string text = statement.dump();
    const std::string sig = Crypto::sign(text, secretKey);
    if (sig.empty()) return {};
    Json file;
    file.set("statement", text).set("signature", Crypto::toBase64(sig));
    return file.dump() + '\n';
}

std::string PackageSignature::verify(std::string_view sigFile, std::string_view sha256Hex, std::int64_t size, std::string_view publicKeyBase64)
{
    const auto key = Crypto::fromBase64(publicKeyBase64, Crypto::kPublicKeyBytes);
    if (!key) return "the publisher key is not a base64 Ed25519 public key";
    if (sigFile.size() > 64 * 1024) return "the signature file is too large";
    const auto file = Json::parse(sigFile);
    const std::string statement = file ? (*file)["statement"].asString() : std::string();
    const auto sig = file ? Crypto::fromBase64((*file)["signature"].asString(), Crypto::kSignatureBytes) : std::nullopt;
    if (statement.empty() || !sig) return "not a package signature file";
    if (!Crypto::verify(statement, *sig, *key)) return "the signature is not valid for the publisher key";
    // only now is the statement trusted enough to parse
    const auto s = Json::parse(statement);
    if (!s || (*s)["type"].asString() != kType) return "the signature is not for a package";
    if ((*s)["sha256"].asString() != base::Text::lower(sha256Hex) || (*s)["size"].integer().value_or(-1) != size)
        return "the signature is for a different package";
    return {};
}

} // namespace updraft::pkg
