// +--------------------------------------------------------------------------------------------------+
// | File:        Repository.h                                                                        |
// | Description: Takes releases and icons into the update folder that UpdateFolder hands out.        |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "AuditLog.h"
#include "FleetTrust.h"
#include "ReleaseShelf.h"
#include "RepositoryOptions.h"
#include "ServerApprover.h"
#include "updraft/base/Json.h"
#include "updraft/base/Sha256.h"
#include "updraft/base/Time.h"
#include "Uploads.h"

#include <cstdint>
#include <filesystem>
#include <map>
#include <memory>
#include <optional>
#include <set>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

// Takes releases and icons into the update folder that UpdateFolder hands out. Off unless --updates-upload is given.
//
//   GET    /admin/releases                       -> {"releases": [{product, version, tag, platforms, bytes, released,
//   by, problem, used}], "bytes", "limit", "upload"} DELETE /admin/releases/<product>/<tag>       only one that
//   channels.json does not name POST   /admin/uploads {"manifest", "signature", "tag"}
//                                                -> {"done": true}, or {"id", "part", "files": [{"name", "size",
//                                                "have"}]}: what is still needed
//   PUT    /admin/uploads/<id>/<n>?at=N          the bytes of file n from there on, at most "part" of them -> {"have",
//   "ready"} DELETE /admin/uploads/<id>                   gives up
//   POST   /admin/icons {"png", "plain"}         base64 (model/SoftwareIcon.h) -> {"icon", "icon_plain"}: their SHA-256
//
// The manifest comes first, signed by an account that may publish (`release`): it says which files there are, how
// large, and their SHA-256, and nothing else is taken. The same POST again says what is missing, and when nothing is,
// puts everything in place, the manifest last. So an upload can stop anywhere and go on later, and a file waits under
// its SHA-256, whichever release wants it. What is published is never changed; a version can only get more systems
// (publish::ReleaseJoin). Used under the server's lock, so nothing here takes long: a file that was sent before a
// restart is checked a piece with each request.
class Repository
{
public:
    using Json = updraft::base::Json;
    using TimePoint = updraft::base::TimePoint;
    using Answer = ServerApprover::Answer;
    using Options = RepositoryOptions;

    Repository(FleetTrust& trust, AuditLog& audit)
        : m_trust(trust),
          m_audit(audit),
          m_uploads(trust, audit, m_shelf)
    {}

    Uploads& uploads() { return m_uploads; }

    void start(const Options& o, const std::string& updates, std::size_t maxRequest);

    bool on() const { return m_opt.on; }

    // Answers what is for here; nullopt for anything else.
    std::optional<Answer> handle(const std::string& method, const std::string& path, const std::string& at,
                                 const std::string& body, TimePoint now);
    // Changes to the catalogue that name an icon nobody uploaded: why, "" for none.
    std::string missingIcon(const Json& changes) const;
    void tick(TimePoint now); // removes uploads nobody went on with, and icons no package has

    static Repository::Answer no(int status, const std::string& why);
    static bool older(const std::filesystem::path& p, std::chrono::hours than);

private:
    Answer list(TimePoint now) const;
    Answer remove(const std::string& product, const std::string& tag, TimePoint now);
    Answer icons(const Json& body, TimePoint now);

    bool lacksIcon(const Json& change, bool plain) const;

    FleetTrust& m_trust;
    AuditLog& m_audit;
    Options m_opt;
    std::string m_folder; // "" = nothing is handed out
    ReleaseShelf m_shelf;
    Uploads m_uploads;
    TimePoint m_swept{};
};
