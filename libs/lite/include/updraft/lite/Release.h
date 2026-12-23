#pragma once
#include "updraft/lite/Export.h"
#include "updraft/lite/Config.h"
#include "updraft/lite/Host.h"
#include "updraft/base/Result.h"
#include "updraft/base/Version.h"
#include "updraft/model/Manifest.h"
#include "updraft/model/Policy.h"

#include <string>

namespace updraft::lite {

// The signed documents in the update folder: <folder>/channels.json and <folder>/releases/<product>/<tag>/manifest.json,
// each with its .sig. A signature is checked over the raw bytes before anything reads them.
class UPDRAFT_LITE_EXPORT Release {
public:
    struct SignedPolicy { Policy policy; std::string sha256; };

    static base::Result<SignedPolicy> policy(Host &host, const Config &config);
    // The manifest, only when it is for this product and version: the folder's name proves nothing.
    static base::Result<Manifest> manifest(Host &host, const Config &config, const Product &product, const base::Version &version);
    static std::string folder(const Paths &paths, const Config &config, const Product &product, const base::Version &version);

private:
    static base::Result<std::string> verified(Host &host, const std::string &path, std::size_t max, const std::string &publicKey);
};

} // namespace updraft::lite
