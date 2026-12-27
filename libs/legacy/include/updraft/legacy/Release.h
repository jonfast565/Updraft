// +--------------------------------------------------------------------------------------------------+
// | File:        Release.h                                                                           |
// | Description: The signed documents in the update folder: <folder>/channels.json with trust.json   |
// |              beside it, and <folder>/releases/<product>/<tag>/manifest.json, each with its .sig. |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/base/Result.h"
#include "updraft/base/Version.h"
#include "updraft/legacy/Config.h"
#include "updraft/legacy/Export.h"
#include "updraft/legacy/Host.h"
#include "updraft/legacy/Product.h"
#include "updraft/model/Manifest.h"

#include <functional>
#include <string>

namespace updraft::legacy
{

// The signed documents in the update folder: <folder>/channels.json with trust.json beside it, and
// <folder>/releases/<product>/<tag>/manifest.json, each with its .sig. Nothing here says whose signature counts: Trust
// does.
class UPDRAFT_LEGACY_EXPORT Release
{
public:
    struct Signed
    {
        std::string bytes;
        std::string signature;
    }; // the file as it is, and the text of its .sig: not checked yet

    using Check = std::function<std::string(const Signed&)>; // "" or why it does not count

    static base::Result<Signed> trust(Host& host, const Config& config);
    static std::string roots(Host& host, const Config& config); // roots.json, "" when there is none
    static base::Result<Signed> policy(Host& host, const Config& config);
    // catalog.json. `known`: the one kept here, which is the answer while the signature over there is the same: it may
    // be long to fetch.
    static base::Result<Signed> catalogue(Host& host, const Config& config, const Signed& known);
    static std::string
    icon(Host& host, const Config& config,
         const std::string& hash); // the plain picture of that name, not checked; "" when there is none
    // The manifest, only when `check` accepts its raw bytes and it is for this product and version: the folder's name
    // proves nothing.
    static base::Result<Manifest> manifest(Host& host, const Config& config, const Product& product,
                                           const base::Version& version, const Check& check);
    static Address folder(const Config& config, const Product& product, const base::Version& version);

private:
    static base::Result<Signed> read(Host& host, const Address& file, std::size_t max);
    static Address inUpdates(const Config& config, const std::string& path);
};

} // namespace updraft::legacy
