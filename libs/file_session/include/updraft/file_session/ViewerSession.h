// +--------------------------------------------------------------------------------------------------+
// | File:        ViewerSession.h                                                                     |
// | Description: The console's side: looks around on the machine's disk, asks for operations and     |
// |              watches all of its queue.                                                           |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/file_session/Export.h"
#include "updraft/file_session/MutexLatch.h"
#include "updraft/file_session/Transfers.h"
#include "updraft/files/Exchange.h"
#include "updraft/files/Listed.h"
#include "updraft/files/Messages.h"
#include "updraft/files/Wire.h"
#include "updraft/session/ViewerLine.h"

#include <chrono>
#include <cstdint>
#include <functional>
#include <map>
#include <memory>
#include <mutex>
#include <string>
#include <vector>

namespace updraft::file_session
{

// The console's side: looks around on the machine's disk, asks for operations and watches all of its queue. Events come
// on the session's threads.
class UPDRAFT_FILE_SESSION_EXPORT ViewerSession
{
public:
    using Messages = files::Messages;

    struct Options
    {
        std::string session;
        std::string machineId;
        sealed::Handshake::KeyPair keys; // the one the grant names
        std::string expectedKey;         // as ViewerLine's
        std::chrono::milliseconds quietEnd = std::chrono::seconds(12);
    };

    struct Events
    {
        std::function<void(const std::string& machineKey, const std::string& code, bool known)> answered;
        std::function<void(const Messages::Welcome&)> welcome;
        // all of a folder; `code`: why not, or "more" when it has more than are shown
        std::function<void(std::uint32_t id, std::vector<files::Entry>, const std::string& code)> entries;
        std::function<void(const Messages::Measured&, const std::string& code)> measured;
        std::function<void(std::uint32_t id, const std::string& code)> done;   // of add() and alter()
        std::function<void(const std::vector<files::Listed>&, bool all)> rows; // that changed; all: others are gone
        std::function<void(const std::string& reason)> ended;
    };

    // `transfers` outlives it.
    ViewerSession(std::unique_ptr<sealed::Link> link, Options options, Transfers& transfers, Events events);
    ~ViewerSession();
    ViewerSession(const ViewerSession&) = delete;
    ViewerSession& operator=(const ViewerSession&) = delete;

    void start() { m_line.start(); }

    void end() { m_line.end("ended-by-viewer"); }

    void confirm() { m_line.confirm(); }

    // Any thread. Before the welcome nothing is sent, and the number is 0.
    std::uint32_t list(const std::string& folder);
    std::uint32_t measure(const std::vector<std::string>& paths);
    // `mine`: for Send the files of this computer, for Get the folder they go to
    std::uint32_t add(const files::Operation& op, const std::vector<std::string>& mine = {});
    std::uint32_t alter(std::uint64_t number, Messages::Change change);

    double roundTripMs() const { return m_line.roundTripMs(); }

private:
    struct Carrier;

    struct Asked
    {
        files::Operation op;
        std::vector<std::string> mine;
    };

    session::ViewerLine::Events events();
    void received(const std::string& plain);
    std::uint32_t number(); // for a question; 0: not now
    void on(const Messages::Welcome& m);
    void on(const Messages::Entries& m, std::size_t size);
    void on(const Messages::Measured& m);
    void on(const Messages::Done& m);
    void on(const Messages::Rows& m);
    void settle(const std::vector<files::Listed>& rows, bool all);
    void leave();

    Transfers& m_transfers;
    Events m_events;
    std::shared_ptr<Carrier> m_carrier;
    std::mutex m_lock;
    bool m_live = false;
    std::uint32_t m_last = 0;
    std::map<std::uint32_t, std::vector<files::Entry>> m_lists;
    std::map<std::uint32_t, Messages::Measured> m_measures;
    std::map<std::uint32_t, Asked> m_adds; // that the machine has no number for yet
    std::vector<files::Listed> m_rows;     // of a list whose end is still to come; the link's thread only
    session::ViewerLine m_line;
};

} // namespace updraft::file_session
