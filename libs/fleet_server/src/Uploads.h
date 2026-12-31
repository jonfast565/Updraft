// +--------------------------------------------------------------------------------------------------+
// | File:        Uploads.h                                                                           |
// | Description: Releases on their way into the update folder, from people and from GitHub: file by  |
// |              file, piece by piece.                                                               |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "AuditLog.h"
#include "FleetTrust.h"
#include "IncomingFile.h"
#include "ReleaseShelf.h"
#include "RepositoryOptions.h"
#include "ServerApprover.h"
#include "updraft/base/Json.h"
#include "updraft/base/Time.h"

#include <chrono>
#include <cstdint>
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

// Releases on their way into the update folder, from people and from GitHub: file by file, piece by piece. One is there
// only when all of it is, and is what was approved.
class Uploads
{
public:
    using Json = updraft::base::Json;
    using TimePoint = updraft::base::TimePoint;
    using Answer = ServerApprover::Answer;
    static constexpr std::size_t kMaxFiles = 200;
    static constexpr std::size_t kMaxWaiting = 20;
    static constexpr std::chrono::hours kKeepUnfinished{ 24 * 7 };

    Uploads(FleetTrust& trust, AuditLog& audit, const ReleaseShelf& shelf)
        : m_trust(trust),
          m_audit(audit),
          m_shelf(shelf)
    {}

    void open(const RepositoryOptions& o, const std::string& folder, std::int64_t part);
    // For whoever brings a release without a request, too: `from` is the GitHub repository it comes from, "" = sent by
    // a person. The answers are those of the addresses above.
    Answer begin(const Json& body, TimePoint now, const std::string& from = {});
    Answer take(const std::string& id, const std::string& n, const std::string& at, std::string_view bytes,
                TimePoint now);
    Answer drop(const std::string& id);
    void forgetOld(TimePoint now); // those nobody went on with, and files no upload wants

private:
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

    static std::string size(std::int64_t bytes);

    std::string prepare(const Json& body, TimePoint now, Upload* u,
                        std::map<std::string, std::int64_t>* sizes) const; // "" or why not
    std::string expect(const std::map<std::string, std::int64_t>& sizes);  // makes room for them; the same
    void forgetAllBut(const std::string& id, const Upload& now);
    void forget(const std::string& id); // with the files no other upload wants
    Answer place(const std::string& id, TimePoint now);
    // Takes out of the upload what the release has already; an answer when there is nothing to upload, or it can't be.
    std::optional<Answer> joinExisting(Upload* upload, std::map<std::string, std::int64_t>* sizes);
    Json progress(const Upload& upload) const; // its files, and how much of each is there

    std::string incoming(const std::string& sha256) const { return m_folder + "/.incoming/" + sha256; }

    FleetTrust& m_trust;
    AuditLog& m_audit;
    const ReleaseShelf& m_shelf;
    RepositoryOptions m_opt;
    std::string m_folder;
    std::int64_t m_part = 0;
    std::map<std::string, Upload> m_uploads;     // by id
    std::map<std::string, IncomingFile> m_files; // by SHA-256
};
