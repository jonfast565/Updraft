#include "updraft/package/PackageSignature.h"

#include "updraft/base/Json.h"
#include "updraft/base/Text.h"
#include "updraft/model/Right.h"

namespace updraft::pkg
{

using base::Json;

std::string PackageSignature::sign(std::string_view sha256Hex, std::int64_t size, std::string_view secretKey,
                                   const CarriedProof::Files& files)
{
    return CarriedProof::make(DocumentKind::Package,
                              Json().set("sha256", base::Text::lower(sha256Hex)).set("size", size).dump(), secretKey,
                              files);
}

std::string PackageSignature::verify(std::string_view sigFile, std::string_view sha256Hex, std::int64_t size,
                                     std::string_view rootKey)
{
    std::string why;
    const auto proof = CarriedProof::check(DocumentKind::Package, Right::kRelease, sigFile, rootKey, &why);

    if (!proof)
    {
        return why;
    }

    // only now is the statement trusted enough to parse
    const auto parsed = Json::parse(proof->text);
    const bool same = parsed && (*parsed)["sha256"].asString() == base::Text::lower(sha256Hex) &&
                      (*parsed)["size"].integer().value_or(-1) == size;

    return same ? std::string() : "the signature is for a different package";
}

} // namespace updraft::pkg
