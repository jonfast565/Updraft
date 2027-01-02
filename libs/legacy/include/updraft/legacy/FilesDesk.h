// +--------------------------------------------------------------------------------------------------+
// | File:        FilesDesk.h                                                                         |
// | Description: A session in which a person of the fleet looks through this computer's disks and    |
// |              moves files: what FilesBroker and file_session::HostSession are for the agent, in   |
// |              one thread.                                                                         |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2027-01-01                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/files/Exchange.h"
#include "updraft/files/HostTalk.h"
#include "updraft/fleet/ApprovedBy.h"
#include "updraft/fleet/Command.h"
#include "updraft/legacy/Desk.h"
#include "updraft/legacy/DeskLink.h"
#include "updraft/legacy/Export.h"
#include "updraft/legacy/FileOrders.h"
#include "updraft/legacy/Host.h"
#include "updraft/legacy/Screen.h"
#include "updraft/legacy/State.h"
#include "updraft/sealed/SecureChannel.h"

#include <cstdint>
#include <memory>
#include <optional>
#include <string>

namespace updraft::legacy
{

// A session in which a person of the fleet looks through this computer's disks and moves files: what FilesBroker and
// file_session::HostSession are for the agent, in one thread. The person here sees who it is and can end it.
class UPDRAFT_LEGACY_EXPORT FilesDesk
{
public:
    // `signing`: seconds this computer needed for its last signature, as for a Desk.
    FilesDesk(Host& host, const Config::Files& config, const State& state, std::string machine, FileOrders& orders,
              std::int64_t signing = 0)
        : m_host(host),
          m_config(config),
          m_state(state),
          m_machine(std::move(machine)),
          m_orders(orders),
          m_signing(signing)
    {}

    Desk::End run(const fleet::Command& c, const fleet::ApprovedBy& by, const std::string& ticket,
                  const Desk::Way& way);

private:
    static constexpr int kNap = 20;   // milliseconds between two looks at an open connection that has nothing
    static constexpr int kHold = 400; // milliseconds a request may wait at the relay, when nothing runs
    static constexpr std::uint64_t kQuiet = 12000; // without a word: it is over
    static constexpr std::uint64_t kJoin =
        12 * 60 * 1000;                          // for the console to appear, and a person to compare the codes
    static constexpr std::int64_t kTooSlow = 8;  // seconds for a signature
    static constexpr std::uint64_t kWorks = 600; // milliseconds for the files, then the other side has its turn

    std::string refusal(const fleet::Command& c) const;
    std::uint64_t milliseconds() const;
    void idle(int ms) const;
    void end(const std::string& reason);
    void received(const std::string& record);
    void begin(const fleet::Command& c, const std::string& by);
    bool goOn(); // the limits, and the person here
    bool work(); // false: there is nothing to do for now
    void serve(DeskLink& link);
    std::string counts() const;

    bool over() const { return !m_reason.empty(); }

    Host& m_host;
    const Config::Files& m_config;
    const State& m_state;
    std::string m_machine;
    FileOrders& m_orders;
    std::int64_t m_signing;

    files::Latch m_latch;
    std::optional<sealed::SecureChannel> m_channel;
    std::shared_ptr<files::Exchange> m_exchange;
    std::unique_ptr<files::HostTalk> m_talk;
    Screen::Banner m_banner;
    std::string m_account;
    std::string m_reason;
    bool m_live = false;
    std::uint64_t m_began = 0;
    std::uint64_t m_joined = 0;
    std::uint64_t m_heard = 0;
    std::uint64_t m_longest = 0;
};

} // namespace updraft::legacy
