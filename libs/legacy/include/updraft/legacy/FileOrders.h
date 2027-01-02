// +--------------------------------------------------------------------------------------------------+
// | File:        FileOrders.h                                                                        |
// | Description: File operations that signed commands ask for, and what the fleet hears of all of    |
// |              them.                                                                               |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2027-01-02                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/files/Courier.h"
#include "updraft/fleet/ApprovedBy.h"
#include "updraft/fleet/Command.h"
#include "updraft/fleet/FileJobBook.h"
#include "updraft/legacy/Commands.h"
#include "updraft/legacy/Config.h"
#include "updraft/legacy/Export.h"
#include "updraft/legacy/FileWork.h"
#include "updraft/legacy/Host.h"
#include "updraft/legacy/KeptFile.h"
#include "updraft/legacy/State.h"
#include "updraft/model/Trust.h"

#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <string>

namespace updraft::legacy
{

// File operations that signed commands ask for, and what the fleet hears of all of them. What can't end now, because
// the fleet server doesn't answer, goes on when this client works again.
class UPDRAFT_LEGACY_EXPORT FileOrders : public files::Courier
{
public:
    using Post =
        std::function<std::string(const std::string& what, const base::Json& body, int* status, base::Json* answer)>;

    struct Around
    {
        Host& host;
        const Config& config;
        State& state;
        const Trust& trust;
        std::string machine;                                                            // what the fleet calls it
        Post post;                                                                      // Membership::files
        std::function<void(const base::Json& report)> say;                              // to the server, now
        std::function<void(const std::string& command, const Commands::Outcome&)> tell; // how an earlier one ended
        std::function<bool()> save;                                                     // the state
    };

    FileOrders(Around around, DiskCalls& calls, const std::string& folder);

    Commands::Outcome job(const fleet::Command& c, const fleet::ApprovedBy& by); // and does it
    std::optional<Commands::Outcome> control(const fleet::JobControl& job);      // nothing: it is about something else
    void work();                                                                 // whatever waits
    std::optional<base::Json> report() const; // the same text as long as nothing changes

    FileWork& files() { return *m_work; }

    std::string buildFolder() const;
    std::string changeRefusal(bool needsTwo) const; // why nothing may be changed here by this command

    std::shared_ptr<Incoming> incoming(const files::Operation& operation) override;
    std::shared_ptr<Outgoing> outgoing(const files::Operation& operation) override;

private:
    static constexpr std::size_t kAtOnce = 2;      // chunks in one request
    static constexpr std::int64_t kTellEvery = 15; // seconds
    static constexpr int kPatience = 1000;         // steps in which nothing moves

    bool allowed(const files::Operation& op) const;

    std::string secret() const { return m_around.state.member.key.substr(0, 32); }

    files::ParcelOut::Lock lockFor(const std::string& command, const std::string& list);
    std::string signature(std::string_view text) const;
    void again();                                                 // those whose other side wasn't there
    void settle(const std::string& mine, Commands::Outcome* how); // tells of what is over, but for `mine`
    void run(const std::string& mine, Commands::Outcome* how);
    void sayNow();

    Around m_around;
    std::unique_ptr<FileWork> m_work;
    KeptFile m_kept;
    fleet::FileJobBook m_jobs;
    std::int64_t m_saidAt = 0;
};

} // namespace updraft::legacy
