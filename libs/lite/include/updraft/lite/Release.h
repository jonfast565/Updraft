#pragma once
#include "updraft/lite/Export.h"
#include "updraft/lite/Config.h"
#include "updraft/lite/Host.h"
#include "updraft/base/Result.h"
#include "updraft/base/Version.h"
#include "updraft/model/Manifest.h"
#include "updraft/model/Policy.h"
#include "updraft/model/TrustedKeys.h"

#include <optional>
#include <string>
#include <string_view>

namespace updraft::lite {

// The signed documents in the update folder: <folder>/channels.json and <folder>/releases/<product>/<tag>/manifest.json,
// each with its .sig. A signature is checked over the raw bytes before anything reads them.
class UPDRAFT_LITE_EXPORT Release {
public:
    struct SignedPolicy { Policy policy; std::string sha256; };

    static base::Result<SignedPolicy> policy(Host &host, const Config &config, const TrustedKeys &keys);
    // The manifest, only when it is for this product and version: the folder's name proves nothing.
    static base::Result<Manifest> manifest(Host &host, const Config &config, const TrustedKeys &keys, const Product &product, const base::Version &version);
    // The keys.json beside the policy, unchecked: TrustedKeys decides what it means. Many folders have none.
    static std::optional<std::string> keys(Host &host, const Config &config, std::string *why);
    static Address folder(const Config &config, const Product &product, const base::Version &version);

private:
    using Verify = std::string (TrustedKeys::*)(std::string_view, std::string_view) const;
    static base::Result<std::string> verified(Host &host, const Address &file, std::size_t max, const TrustedKeys &keys, Verify verify);
    static Address inUpdates(const Config &config, const std::string &path);
};

} // namespace updraft::lite
