// +--------------------------------------------------------------------------------------------------+
// | File:        CachedFile.h                                                                        |
// | Description: The cached package is the one the signed manifest describes: same SHA-256 and size. |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-30                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/base/Crypto.h"
#include "updraft/base/Sha256.h"
#include "updraft/base/Text.h"
#include "updraft/model/Artifact.h"

namespace updraft::agent
{

// The cached package is the one the signed manifest describes: same SHA-256 and size.
struct CachedFile
{
    static bool matches(const std::string& path, const Artifact& a)
    {
        std::int64_t size = -1;
        const auto sha = base::Sha256::file(path, &size);

        return sha && base::Text::lower(base::Crypto::toHex(*sha)) == base::Text::lower(a.sha256) && size == a.size;
    }
};

} // namespace updraft::agent
