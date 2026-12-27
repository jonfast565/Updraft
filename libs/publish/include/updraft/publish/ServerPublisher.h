// +--------------------------------------------------------------------------------------------------+
// | File:        ServerPublisher.h                                                                   |
// | Description: Puts signed releases and icons into the update folder of a fleet server (POST       |
// |              /admin/uploads, /admin/icons), for an admin or a build system.                      |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/base/Error.h"
#include "updraft/base/Json.h"
#include "updraft/base/Result.h"
#include "updraft/publish/BuiltManifest.h"
#include "updraft/publish/Export.h"

#include <cstdint>
#include <functional>
#include <map>
#include <string>
#include <string_view>
#include <vector>

namespace updraft::publish
{

// Puts signed releases and icons into the update folder of a fleet server (POST /admin/uploads, /admin/icons), for an
// admin or a build system. The server takes only what is signed by an account that may publish. Files go in parts:
// stopped anywhere, the next call goes on from there. Blocks, so not for a window's thread.
class UPDRAFT_PUBLISH_EXPORT ServerPublisher
{
public:
    struct Place
    {
        std::string server;
        std::string token;
    }; // its address, and a session or the shared token

    struct Host
    {
        std::function<void(std::int64_t sent, std::int64_t all)> progress; // bytes, of all files that go
        std::function<bool()> cancelled;
    };

    struct Release
    {
        std::string product;
        std::string version;
        std::string tag;
    };

    struct Icon
    {
        std::string png;
        std::string plain;
    }; // of a catalogue's package: the SHA-256 of each

    explicit ServerPublisher(Place to, Host host = {});

    // `files`: what the manifest names, by file name. When that version is there already, signed with the same key, it
    // now has the systems of both, signed again. `tag`: "" = "v<version>".
    base::Result<Release> release(BuiltManifest built, const std::vector<std::string>& files,
                                  std::string_view secretKey, const std::string& tag = {}) const;
    base::Result<Icon> icon(const std::string& png, const std::string& plain) const;

    static std::string problem(const Place& to); // "" when a token may be sent there: https, or http to this computer

private:
    struct Reply
    {
        int status = 0;
        std::string body;
        base::Json json;
        std::string error;
    };

    Reply send(const std::string& method, const std::string& path, const std::string& type, std::string body) const;
    Reply sure(const std::string& method, const std::string& path, const std::string& type,
               const std::string& body) const; // tries again when nobody answers
    base::Result<BuiltManifest> joined(BuiltManifest built, const std::string& tag, std::string_view secretKey) const;
    std::string put(const std::string& id, std::size_t number, const base::Json& file, const std::string& path,
                    std::int64_t part, std::int64_t before, std::int64_t all) const;
    // Sends what the server still wants of an upload; `named`: the files here by their name. "" or why not.
    std::string putAll(const base::Json& upload, const std::map<std::string, std::string>& named) const;
    static base::Error failed(const Reply& r, const std::string& what);

    Place m_to;
    Host m_host;
};

} // namespace updraft::publish
