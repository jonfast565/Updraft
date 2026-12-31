// +--------------------------------------------------------------------------------------------------+
// | File:        Repository.h                                                                        |
// | Description: Takes releases and icons into the update folder that UpdateFolder hands out.        |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-30                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "AuditLog.h"
#include "FleetTrust.h"
#include "ServerApprover.h"
#include "updraft/base/Json.h"
#include "updraft/base/Sha256.h"
#include "updraft/base/Time.h"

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

    struct Options
    {
        bool on = false;                               // people may send releases and pictures
        bool follows = false;                          // it takes releases from GitHub (ReleaseFollower.h)
        std::int64_t limit = std::int64_t(100) << 30;  // all of the folder
        std::int64_t keepFree = std::int64_t(2) << 30; // on its disk
        static bool limitFrom(const std::string& gib, Options* o);
        static std::string problem(const Options& o, const std::string& updates,
                                   const std::string& rootFile); // "" when they go together
    };

    static constexpr std::size_t kMaxFiles = 200;
    static constexpr std::size_t kMaxWaiting = 20;
    static constexpr std::size_t kMaxReleases = 2000;
    static constexpr std::int64_t kCheckAtOnce = 64 * 1024 * 1024;
    static constexpr std::chrono::hours kKeepUnfinished{ 24 * 7 };

    Repository(FleetTrust& trust, AuditLog& audit)
        : m_trust(trust),
          m_audit(audit)
    {}

    void start(const Options& o, const std::string& updates, std::size_t maxRequest);

    bool on() const { return m_opt.on; }

    // Answers what is for here; nullopt for anything else.
    std::optional<Answer> handle(const std::string& method, const std::string& path, const std::string& at,
                                 const std::string& body, TimePoint now);
    // For whoever brings a release without a request, too: `from` is the GitHub repository it comes from, "" = sent by
    // a person. The answers are those of the addresses above.
    Answer begin(const Json& body, TimePoint now, const std::string& from = {});
    Answer take(const std::string& id, const std::string& n, const std::string& at, std::string_view bytes,
                TimePoint now);
    Answer drop(const std::string& id);
    // Changes to the catalogue that name an icon nobody uploaded: why, "" for none.
    std::string missingIcon(const Json& changes) const;
    void tick(TimePoint now); // removes uploads nobody went on with, and icons no package has

private:
    // one that is coming, by its SHA-256
    struct File
    {
        std::int64_t size = 0;
        std::int64_t have = 0;
        std::int64_t checked = 0;
        std::unique_ptr<updraft::base::Sha256> hash = std::make_unique<updraft::base::Sha256>();
        bool ready = false;

        void startOver()
        {
            *this = File
            {
                size
            };
        }
    };

    struct Upload
    {
        std::string product;
        std::string version;
        std::string tag;
        std::string json;
        std::string signature;
        std::string from;                                       // the GitHub repository, "" = a person sent it
        std::vector<std::pair<std::string, std::string>> files; // name and SHA-256
        TimePoint touched{};
        bool wants(const std::string& sha256) const;
    };

    static Repository::Answer no(int status, const std::string& why);
    static bool older(const std::filesystem::path& p, std::chrono::hours than);

    Answer list(TimePoint now) const;
    Answer remove(const std::string& product, const std::string& tag, TimePoint now);
    Answer icons(const Json& body, TimePoint now);

    std::string prepare(const Json& body, TimePoint now, Upload* u,
                        std::map<std::string, std::int64_t>* sizes) const; // "" or why not
    std::string expect(const std::map<std::string, std::int64_t>& sizes);  // makes room for them; the same
    void forgetAllBut(const std::string& id, const Upload& now);
    void forget(const std::string& id); // with the files no other upload wants
    Answer place(const std::string& id, TimePoint now);
    Json describe(const std::string& product, const std::string& tag, const Json& policy, const updraft::Trust& trust,
                  TimePoint now) const;
    // Whose certificate the release goes by, nullopt = nobody's in the trust file.
    static std::optional<std::string> approverOf(const updraft::Trust& trust, const std::string& manifest,
                                                 const std::string& signature);
    static void findTags(const std::filesystem::path& product, std::set<std::pair<std::string, std::string>>* found);
    // Takes out of the upload what the release has already; an answer when there is nothing to upload, or it can't be.
    std::optional<Answer> joinExisting(Upload* upload, std::map<std::string, std::int64_t>* sizes);
    Json progress(const Upload& upload) const; // its files, and how much of each is there
    bool lacksIcon(const Json& change, bool plain) const;
    static std::string append(File* f, const std::string& path, std::string_view bytes);
    static void check(File* f, const std::string& path); // goes on with it, for a while

    std::string incoming(const std::string& sha256) const { return m_folder + "/.incoming/" + sha256; }

    std::string releaseOf(const std::string& product, const std::string& tag) const
    {
        return m_folder + "/releases/" + product + "/" + tag;
    }

    static std::int64_t bytesIn(const std::string& folder);
    static bool names(const Json& policy, const std::string& product, const std::string& version);
    Json policy() const;

    FleetTrust& m_trust;
    AuditLog& m_audit;
    Options m_opt;
    std::string m_folder; // "" = nothing is handed out
    std::int64_t m_part = 0;
    std::map<std::string, Upload> m_uploads;
    std::map<std::string, File> m_files;
    TimePoint m_swept{};
};
